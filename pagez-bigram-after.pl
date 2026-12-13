#!/usr/bin/env perl
use strict;
use warnings;
use bytes;

binmode(STDIN);
binmode(STDOUT);
binmode(STDERR);
STDERR->autoflush(1);

my $ignore_nl = grep { $_ eq '--nonl' } @ARGV;
local $/;
my $input = <STDIN> // '';

my $ESC         = 0xFF; # 255 = escape prefix for raw byte or multi-byte UTF-8 sequence
my $CR_MAP      = 30;   # 0x1E = \r
my $NL_MAP      = 31;   # 0x1F = \n
my $MAX_DICT    = 127;  # Tokens 0x80..0xFE -> offset 0..126
my $MAX_BIGRAMS = 29;   # Tokens 0x01..0x1D -> 29 pairs * 2 bytes = 58 bytes
my $HDR_SIZE    = 1 + $MAX_DICT + ($MAX_BIGRAMS * 2); # 186 bytes total

sub utf8_seq_len {
    my ($b) = @_;
    return 1 if $b < 0x80;
    return 2 if ($b & 0xE0) == 0xC0;
    return 3 if ($b & 0xF0) == 0xE0;
    return 4 if ($b & 0xF8) == 0xF0;
    return 1;
}

# --- Exact 6502-equivalent decoder ---
sub decode_stream {
    my ($dict_ref, $bi_ref, $enc_ref) = @_;
    my @out;
    my $idx = 0;
    while ($idx <= $#$enc_ref) {
        my $b = $enc_ref->[$idx++];
        if ($b == $ESC) {
            my $lead = $enc_ref->[$idx++];
            push @out, $lead;
            my $extra = utf8_seq_len($lead) - 1;
            for (1 .. $extra) {
                push @out, $enc_ref->[$idx++] if $idx <= $#$enc_ref;
            }
        } elsif ($b >= 1 && $b <= $MAX_BIGRAMS) {
            my $bi_off = ($b - 1) * 2;
            for my $c ($bi_ref->[$bi_off], $bi_ref->[$bi_off + 1]) {
                push @out, ($c == $CR_MAP) ? 13 : ($c == $NL_MAP) ? 10 : $c;
            }
        } elsif ($b == $CR_MAP) {
            push @out, 13;
        } elsif ($b == $NL_MAP) {
            push @out, 10;
        } elsif ($b < 0x80) {
            push @out, $b;
        } else {
            my $off = $b & 0x7F;
            my $fb = $dict_ref->[$off] & 0x7F;
            push @out, ($fb == $CR_MAP) ? 13 : ($fb == $NL_MAP) ? 10 : $fb;
            $off++;
            while ($off <= $#$dict_ref) {
                my $nb = $dict_ref->[$off];
                last if $nb == 0;
                my $ch = $nb & 0x7F;
                push @out, ($ch == $CR_MAP) ? 13 : ($ch == $NL_MAP) ? 10 : $ch;
                last if $nb >= 0x80;
                $off++;
            }
        }
    }
    return @out;
}

# --- AUTO-DECODE MODE ---
if (length($input) >= $HDR_SIZE && ord(substr($input, 0, 1)) == 0x00) {
    my @dict_in  = unpack("C*", substr($input, 1, $MAX_DICT));
    my @bi_in    = unpack("C*", substr($input, 1 + $MAX_DICT, $MAX_BIGRAMS * 2));
    my @enc_in   = unpack("C*", substr($input, $HDR_SIZE));
    my @restored = decode_stream(\@dict_in, \@bi_in, \@enc_in);
    print STDOUT pack("C*", @restored);
    printf STDERR "Decoded %d B -> %d B\n", length($input), scalar(@restored);
    exit 0;
}

# --- ENCODE MODE ---
$input =~ tr/\r\n//d if $ignore_nl;

my @raw_bytes = unpack("C*", $input);
my @prepared;
my @esc_runs;
my $seg_str = '';

my $i = 0;
while ($i <= $#raw_bytes) {
    my $b = $raw_bytes[$i];
    if ($b == 13) {
        push @prepared, $CR_MAP;
        $seg_str .= chr($CR_MAP);
        $i++;
    } elsif ($b == 10) {
        push @prepared, $NL_MAP;
        $seg_str .= chr($NL_MAP);
        $i++;
    } elsif ($b >= 0x80 || $b == 0 || ($b >= 1 && $b <= $MAX_BIGRAMS) || $b == $CR_MAP || $b == $NL_MAP) {
        my $slen = utf8_seq_len($b);
        $slen = scalar(@raw_bytes) - $i if $i + $slen > scalar(@raw_bytes);
        push @esc_runs, [ @raw_bytes[$i .. $i + $slen - 1] ];
        push @prepared, -$#esc_runs - 1;
        $seg_str .= "\xFF";
        $i += $slen;
    } else {
        push @prepared, $b;
        $seg_str .= chr($b);
        $i++;
    }
}

my $full_len = length($seg_str);
my $train_str = '';
if ($full_len <= 65536) {
    $train_str = $seg_str;
} else {
    my $slices = 32;
    my $slice_sz = 2048;
    my $step = int($full_len / $slices);
    for my $s (0 .. $slices - 1) {
        $train_str .= "\xFF" if $s > 0;
        $train_str .= substr($seg_str, $s * $step, $slice_sz);
    }
}
my $tlen = length($train_str);
my $scale_factor = $full_len / ($tlen || 1);

my @dict_bytes;
my %tok_for_str;
my @word_start_for_off;

sub pack_words_to_dict {
    my (@words) = @_;
    @dict_bytes = ();
    @word_start_for_off = ();

    for my $w (@words) {
        my @cbytes = unpack("C*", $w);
        my $w_start;
        if (@dict_bytes && (($dict_bytes[-1] & 0x7F) == $cbytes[0])) {
            $w_start = $#dict_bytes;
            $dict_bytes[-1] |= 0x80;
            push @dict_bytes, @cbytes[1 .. $#cbytes];
        } else {
            $dict_bytes[-1] |= 0x80 if @dict_bytes;
            $w_start = scalar(@dict_bytes);
            push @dict_bytes, ($cbytes[0] | 0x80), @cbytes[1 .. $#cbytes];
        }
        $dict_bytes[-1] |= 0x80;
        for my $p ($w_start .. $#dict_bytes) {
            $word_start_for_off[$p] //= $w_start;
        }
    }
}

sub rebuild_lookup {
    %tok_for_str = ();
    my $len = scalar(@dict_bytes);
    for my $start (0 .. $len - 1) {
        my $b0 = $dict_bytes[$start];
        my $s = chr($b0 & 0x7F);
        for my $p ($start + 1 .. $len - 1) {
            my $b = $dict_bytes[$p];
            last if $b == 0;
            $s .= chr($b & 0x7F);
            last if $b >= 0x80;
        }
        if (length($s) >= 2) {
            $tok_for_str{$s} //= (0x80 | $start);
        }
    }
}

sub format_c_str {
    my (@bytes) = @_;
    my $bs  = chr(92);
    my $out = '';
    my $k   = 0;
    while ($k <= $#bytes) {
        my $b = $bytes[$k];
        if ($b == 10)      { $out .= $bs . 'n'; $k++; }
        elsif ($b == 13)   { $out .= $bs . 'r'; $k++; }
        elsif ($b == 9)    { $out .= $bs . 't'; $k++; }
        elsif ($b == 34)   { $out .= $bs . '"'; $k++; }
        elsif ($b == 92)   { $out .= $bs . $bs; $k++; }
        elsif ($b >= 32 && $b <= 126) {
            $out .= chr($b);
            $k++;
        } elsif ($b >= 0xC0) {
            my $slen = utf8_seq_len($b);
            $slen = scalar(@bytes) - $k if $k + $slen > scalar(@bytes);
            $out .= pack("C*", @bytes[$k .. $k + $slen - 1]);
            $k += $slen;
        } else {
            $out .= sprintf('%sx%02x', $bs, $b);
            $k++;
        }
    }
    return $out;
}

my %raw_freq;
for (my $pos = 0; $pos < $tlen; $pos++) {
    next if ord(substr($train_str, $pos, 1)) == 0xFF;
    for my $L (2 .. 10) {
        last if $pos + $L > $tlen;
        my $sub = substr($train_str, $pos, $L);
        last if index($sub, "\xFF") >= 0;
        $raw_freq{$sub}++;
    }
}

my @pool = sort {
    ((length($b) - 1) * $raw_freq{$b}) <=> ((length($a) - 1) * $raw_freq{$a})
} grep { $raw_freq{$_} >= 3 } keys %raw_freq;
splice(@pool, 600) if @pool > 600;

sub score_uncovered_sample {
    my ($mask_ref) = @_;
    my %freq;
    for (my $pos = 0; $pos < $tlen; $pos++) {
        next if ord(substr($train_str, $pos, 1)) == 0xFF || ord(substr($$mask_ref, $pos, 1)) == 1;
        for my $L (2 .. 10) {
            last if $pos + $L > $tlen;
            last if ord(substr($train_str, $pos + $L - 1, 1)) == 0xFF;
            last if ord(substr($$mask_ref, $pos + $L - 1, 1)) == 1;
            $freq{substr($train_str, $pos, $L)}++;
        }
    }
    return \%freq;
}

my $interrupted = 0;
$SIG{INT} = sub {
    $interrupted = 1;
    print STDERR "\n[Caught ^C] Stopping search and emitting current best solution...\n";
};

# --- Phase 1: Train 127B High-Bit Dictionary (0x80..0xFE) ---
my @chosen_words;
my $covered_mask = "\0" x $tlen;
my $cum_saved_est = 0;
my $step = 0;

while (!$interrupted && scalar(@dict_bytes) < $MAX_DICT) {
    my $ufreq = score_uncovered_sample(\$covered_mask);
    my ($best_str, $best_gain, $replace_idx) = ('', 0, -1);

    for my $cand (@pool) {
        next if exists $tok_for_str{$cand};
        my $clen = length($cand);

        my @subs;
        for my $idx (0 .. $#chosen_words) {
            push @subs, $idx if index($cand, $chosen_words[$idx]) >= 0;
        }
        next if @subs && $cand =~ /^ +$/;

        my $u_hits = $ufreq->{$cand} // 0;
        next if !@subs && $u_hits < 3;

        my @trial;
        if (@subs) {
            my %drop = map { $_ => 1 } @subs;
            for my $idx (0 .. $#chosen_words) {
                if ($idx == $subs[0]) {
                    push @trial, $cand;
                } elsif (!$drop{$idx}) {
                    push @trial, $chosen_words[$idx];
                }
            }
        } else {
            @trial = (@chosen_words, $cand);
        }

        my $trial_bytes = 0;
        my $prev_last = -1;
        for my $w (@trial) {
            my $ov = ($prev_last >= 0 && $prev_last == ord(substr($w, 0, 1))) ? 1 : 0;
            $trial_bytes += length($w) - $ov;
            $prev_last = ord(substr($w, -1, 1));
        }
        next if $trial_bytes > $MAX_DICT;

        my $delta_bytes = $trial_bytes - scalar(@dict_bytes);
        my $gain;
        if (@subs) {
            my $old_savings = 0;
            for my $idx (@subs) {
                my $sw = $chosen_words[$idx];
                $old_savings += (length($sw) - 1) * ($raw_freq{$sw} // 0);
            }
            my $new_savings = ($clen - 1) * $raw_freq{$cand};
            $gain = $new_savings - $old_savings - ($delta_bytes > 0 ? $delta_bytes : 1);
        } else {
            $gain = ($clen - 1) * $u_hits - $delta_bytes;
        }

        if ($gain > $best_gain) {
            $best_gain   = $gain;
            $best_str    = $cand;
            $replace_idx = @subs ? $subs[0] : -1;
        }
    }

    last if $best_gain <= 2 || $best_str eq '';

    if ($replace_idx >= 0) {
        my @next_words;
        my $inserted = 0;
        for my $w (@chosen_words) {
            if (index($best_str, $w) >= 0) {
                if (!$inserted) {
                    push @next_words, $best_str;
                    $inserted = 1;
                }
            } else {
                push @next_words, $w;
            }
        }
        @chosen_words = @next_words;
    } else {
	push @chosen_words, $best_str;
    }
    pack_words_to_dict(@chosen_words);
    rebuild_lookup();
    $covered_mask = "\0" x $tlen;
    my $cov_bytes = 0;
    my $tok_count = 0;
    my $p = 0;
    while ($p < $tlen) {
	if (ord(substr($train_str, $p, 1)) == 0xFF) {
	    $p++;
	    next;
	}
	my $hit_len = 0;
	my $max_t = ($tlen - $p < 10) ? ($tlen - $p) : 10;
	for (my $L = $max_t; $L >= 2; $L--) {
	    if (exists $tok_for_str{substr($train_str, $p, $L)}) {
		$hit_len = $L;
		last;
	    }
	}
	if ($hit_len >= 2) {
	    substr($covered_mask, $p, $hit_len, "\x01" x $hit_len);
	    $cov_bytes += $hit_len;
	    $tok_count++;
	    $p += $hit_len;
	} else {
	    $p++;
	}
    }
    $step++;
    my $sample_saved   = $cov_bytes - $tok_count;
    my $est_full_saved = int($sample_saved * $scale_factor);
    my $step_saved     = $est_full_saved - $cum_saved_est;
    $cum_saved_est     = $est_full_saved;
    my $est_pct        = scalar(@raw_bytes)
	? 100.0 * (scalar(@raw_bytes) - $cum_saved_est + $HDR_SIZE) / scalar(@raw_bytes)
	: 0;
    printf STDERR qq{[%2d] dict=%3d/127B  +%6dB saved (tot=%7dB)  est=%5.1f%%  %s "%s"\n},
	$step, scalar(@dict_bytes), $step_saved, $cum_saved_est, $est_pct,
	($replace_idx >= 0 ? 'UPG' : 'ADD'),
	format_c_str(unpack("C*", $best_str));
}

# --- Phase 2: Fill 29 Low-Control Bigram Slots (0x01..0x1D) with top remaining 2-byte pairs ---

    my %rem_bi_freq;
for (my $p = 0; $p < $tlen - 1; $p++) {
    next if ord(substr($covered_mask, $p, 1)) == 1 || ord(substr($covered_mask, $p + 1, 1)) == 1;
    my $b1 = ord(substr($train_str, $p, 1));
    my $b2 = ord(substr($train_str, $p + 1, 1));
    next if $b1 == 0xFF || $b2 == 0xFF;
    my $pair = chr($b1) . chr($b2);
    next if exists $tok_for_str{$pair};
    $rem_bi_freq{$pair}++;
}
my @top_bigrams = sort { $rem_bi_freq{$b} <=> $rem_bi_freq{$a} }
grep { $rem_bi_freq{$_} >= 3 } keys %rem_bi_freq;
splice(@top_bigrams, $MAX_BIGRAMS) if @top_bigrams > $MAX_BIGRAMS;
my @bigram_bytes;
for my $idx (0 .. $#top_bigrams) {
    my $pair = $top_bigrams[$idx];
    $tok_for_str{$pair} = 1 + $idx; # Maps to control token 0x01..0x1D
    push @bigram_bytes, unpack("C*", $pair);
}
push @bigram_bytes, 0 while scalar(@bigram_bytes) < ($MAX_BIGRAMS * 2);

# --- Phase 3: Single linear pass over full input to encode ---

    my @encoded;
my $plen = scalar(@prepared);
my $pos = 0;
while ($pos < $plen) {
    my $val = $prepared[$pos];
    if ($val < 0) {
	my $run = $esc_runs[-$val - 1];
	push @encoded, $ESC, @$run;
	$pos++;
	next;
    }
    my $matched = 0;
    my $max_try = ($plen - $pos < 10) ? ($plen - $pos) : 10;
    my $avail = 0;
    while ($avail < $max_try && $prepared[$pos + $avail] >= 0) {
	$avail++;
    }
    for (my $L = $avail; $L >= 2; $L--) {
	my $sub = substr($seg_str, $pos, $L);
	if (exists $tok_for_str{$sub}) {
	    push @encoded, $tok_for_str{$sub};
	    $pos += $L;
	    $matched = 1;
	    last;
	}
    }
    if (!$matched) {
	push @encoded, $val;
	$pos++;
    }
}
my @padded_dict = @dict_bytes;
push @padded_dict, 0 while scalar(@padded_dict) < $MAX_DICT;
print STDOUT pack("C*", 0x00, @padded_dict, @bigram_bytes, @encoded);
my %tok_hits;
for my $b (@encoded) {
    $tok_hits{$b}++ if ($b >= 0x80 && $b < $ESC) || ($b >= 1 && $b <= $MAX_BIGRAMS);
}
my $dict_len      = scalar(@dict_bytes);
my $payload_bytes = scalar(@encoded);
my $total_bytes   = $HDR_SIZE + $payload_bytes;
my $orig_bytes    = scalar(@raw_bytes);
printf STDERR "Orig: %d B | Hdr: %d B (127B dict + 58B bigrams) | Payload: %d B (%.1f%%) | Total: %d B (%.1f%%)\n",
    $orig_bytes, $HDR_SIZE,
    $payload_bytes, $orig_bytes ? (100.0 * $payload_bytes / $orig_bytes) : 0,
    $total_bytes, $orig_bytes ? (100.0 * $total_bytes / $orig_bytes) : 0;
print STDERR "--- Used High-Bit Dictionary Offsets (0x80..0xFE) ---\n";
for my $off (0 .. $#dict_bytes) {
    my $tok = 0x80 | $off;
    next unless $tok_hits{$tok};
    my @exp;
    my $fb = $dict_bytes[$off] & 0x7F;
    push @exp, ($fb == $CR_MAP) ? 13 : ($fb == $NL_MAP) ? 10 : $fb;
    for (my $p = $off + 1; $p <= $#dict_bytes; $p++) {
	my $nb = $dict_bytes[$p];
	last if $nb == 0;
	my $ch = $nb & 0x7F;
	push @exp, ($ch == $CR_MAP) ? 13 : ($ch == $NL_MAP) ? 10 : $ch;
	last if $nb >= 0x80;
    }
    my $w_start = $word_start_for_off[$off] // $off;
    my $indent = ' ' x ($off - $w_start);
    printf STDERR qq{off=%3d (0x%02X) hits=%6d len=%2d : %s"%s"\n},
	$off, $tok, $tok_hits{$tok}, scalar(@exp), $indent, format_c_str(@exp);
}
print STDERR "--- Used Low-Control Bigrams (0x01..0x1D) ---\n";
for my $idx (0 .. $#top_bigrams) {
    my $tok = 1 + $idx;
    next unless $tok_hits{$tok};
    my @exp = map { ($_ == $CR_MAP) ? 13 : ($_ == $NL_MAP) ? 10 : $_ } unpack("C*", $top_bigrams[$idx]);
    printf STDERR qq{slot=%2d (0x%02X) hits=%6d len= 2 : "%s"\n},
	$idx, $tok, $tok_hits{$tok}, format_c_str(@exp);
}
