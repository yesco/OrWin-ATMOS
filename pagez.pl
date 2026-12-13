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

# Expand a single low byte (0x01..0x7F) into output byte(s)
sub expand_low_byte {
    my ($c, $bi_ref, $out_ref) = @_;
    if ($c >= 1 && $c <= $MAX_BIGRAMS) {
        my $bi_off = ($c - 1) * 2;
        for my $bc ($bi_ref->[$bi_off], $bi_ref->[$bi_off + 1]) {
            push @$out_ref, ($bc == $CR_MAP) ? 13 : ($bc == $NL_MAP) ? 10 : $bc;
        }
    } elsif ($c == $CR_MAP) {
        push @$out_ref, 13;
    } elsif ($c == $NL_MAP) {
        push @$out_ref, 10;
    } else {
        push @$out_ref, $c;
    }
}

# Exact 6502-equivalent decoder (supports bigram tokens inside dictionary entries)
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
        } elsif ($b < 0x80) {
            expand_low_byte($b, $bi_ref, \@out);
        } else {
            my $off = $b & 0x7F;
            expand_low_byte($dict_ref->[$off] & 0x7F, $bi_ref, \@out);
            $off++;
            while ($off <= $#$dict_ref) {
                my $nb = $dict_ref->[$off];
                last if $nb == 0;
                expand_low_byte($nb & 0x7F, $bi_ref, \@out);
                last if $nb >= 0x80;
                $off++;
            }
        }
    }
    return @out;
}

# Auto-decode mode if first byte of STDIN is 0x00
if (length($input) >= $HDR_SIZE && ord(substr($input, 0, 1)) == 0x00) {
    my @dict_in  = unpack("C*", substr($input, 1, $MAX_DICT));
    my @bi_in    = unpack("C*", substr($input, 1 + $MAX_DICT, $MAX_BIGRAMS * 2));
    my @enc_in   = unpack("C*", substr($input, $HDR_SIZE));
    my @restored = decode_stream(\@dict_in, \@bi_in, \@enc_in);
    print STDOUT pack("C*", @restored);
    printf STDERR "Decoded %d B -> %d B\n", length($input), scalar(@restored);
    exit 0;
}

# Prepare raw input bytes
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

sub make_sample {
    my ($s) = @_;
    return $s if length($s) <= 65536;
    my $out  = '';
    my $step = int(length($s) / 32);
    for my $k (0 .. 31) {
        $out .= "\xFF" if $k > 0;
        $out .= substr($s, $k * $step, 2048);
    }
    return $out;
}

# Stage 1: Greedily pick top 29 non-overlapping bigrams (0x01..0x1D)
my $t0      = make_sample($seg_str);
my $tlen0   = length($t0);
my $bi_mask = "\0" x $tlen0;
my @top_bigrams;
my %bi_to_tok;

for my $slot (1 .. $MAX_BIGRAMS) {
    my %cur_bi;
    for (my $p = 0; $p < $tlen0 - 1; $p++) {
        next if ord(substr($bi_mask, $p, 1)) || ord(substr($bi_mask, $p + 1, 1));
        my $c1 = ord(substr($t0, $p, 1));
        my $c2 = ord(substr($t0, $p + 1, 1));
        next if $c1 == 0xFF || $c2 == 0xFF;
        $cur_bi{chr($c1) . chr($c2)}++;
    }
    my ($best_bi) = sort { $cur_bi{$b} <=> $cur_bi{$a} } grep { $cur_bi{$_} >= 4 } keys %cur_bi;
    last unless defined $best_bi;

    push @top_bigrams, $best_bi;
    $bi_to_tok{$best_bi} = $slot;

    my $pos = 0;
    while ((my $hit = index($t0, $best_bi, $pos)) >= 0) {
        if (!ord(substr($bi_mask, $hit, 1)) && !ord(substr($bi_mask, $hit + 1, 1))) {
            substr($bi_mask, $hit, 2, "\x01\x01");
            $pos = $hit + 2;
        } else {
            $pos = $hit + 1;
        }
    }
}

my @bigram_bytes = map { unpack("C*", $_) } @top_bigrams;
push @bigram_bytes, 0 while scalar(@bigram_bytes) < ($MAX_BIGRAMS * 2);

# Apply Stage 1 bigrams to full stream before training Stage 2 dictionary
my @stage1_prep;
my $stage1_str = '';
my $p0 = 0;
while ($p0 <= $#prepared) {
    my $v = $prepared[$p0];
    if ($v < 0) {
        push @stage1_prep, $v;
        $stage1_str .= "\xFF";
        $p0++;
    } elsif ($p0 + 1 <= $#prepared && $prepared[$p0 + 1] >= 0) {
        my $pair = chr($v) . chr($prepared[$p0 + 1]);
        if (exists $bi_to_tok{$pair}) {
            my $btok = $bi_to_tok{$pair};
            push @stage1_prep, $btok;
            $stage1_str .= chr($btok);
            $p0 += 2;
        } else {
            push @stage1_prep, $v;
            $stage1_str .= chr($v);
            $p0++;
        }
    } else {
        push @stage1_prep, $v;
        $stage1_str .= chr($v);
        $p0++;
    }
}
my $train_s1     = make_sample($stage1_str);
my $tlen         = length($train_s1);
my $scale_factor = length($stage1_str) / ($tlen || 1);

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
        my $s  = chr($b0 & 0x7F);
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

# Stage 2: Train 127B High-Bit Dictionary over Stage-1 tokens
my %raw_freq;
for (my $pos = 0; $pos < $tlen; $pos++) {
    next if ord(substr($train_s1, $pos, 1)) == 0xFF;
    for my $L (2 .. 10) {
        last if $pos + $L > $tlen;
        last if ord(substr($train_s1, $pos + $L - 1, 1)) == 0xFF;
        $raw_freq{substr($train_s1, $pos, $L)}++;
    }
}

my @pool = sort {
    ((length($b) - 1) * $raw_freq{$b}) <=> ((length($a) - 1) * $raw_freq{$a})
} grep { $raw_freq{$_} >= 3 } keys %raw_freq;
splice(@pool, 600) if @pool > 600;

my $interrupted   = 0;
my @chosen_words;
my $covered_mask  = "\0" x $tlen;
my $cum_saved_est = scalar(@raw_bytes) - scalar(@stage1_prep);
my $step          = 0;

$SIG{INT} = sub {
    $interrupted = 1;
    print STDERR "\n[Caught ^C] Stopping search and emitting current best solution...\n";
};

printf STDERR "Stage 1 (29 bigrams): %d B -> %d B (%.1f%%)\n",
    scalar(@raw_bytes), scalar(@stage1_prep),
    100.0 * scalar(@stage1_prep) / (scalar(@raw_bytes) || 1);

while (!$interrupted && scalar(@dict_bytes) < $MAX_DICT) {
    my %ufreq;
    for (my $pos = 0; $pos < $tlen; $pos++) {
        next if ord(substr($train_s1, $pos, 1)) == 0xFF || ord(substr($covered_mask, $pos, 1));
        for my $L (2 .. 10) {
            last if $pos + $L > $tlen;
            last if ord(substr($train_s1, $pos + $L - 1, 1)) == 0xFF;
            last if ord(substr($covered_mask, $pos + $L - 1, 1));
            $ufreq{substr($train_s1, $pos, $L)}++;
        }
    }

    my ($best_str, $best_gain, $replace_idx) = ('', 0, -1);

    for my $cand (@pool) {
        next if exists $tok_for_str{$cand};
        my @subs = grep { index($cand, $chosen_words[$_]) >= 0 } (0 .. $#chosen_words);
        next if @subs && $cand =~ /^ +$/;

        my $u_hits = $ufreq{$cand} // 0;
        next if !@subs && $u_hits < 3;

        my %drop = map { $_ => 1 } @subs;
        my @trial = @subs
            ? (map { $_ == $subs[0] ? $cand : $drop{$_} ? () : $chosen_words[$_] } (0 .. $#chosen_words))
            : (@chosen_words, $cand);

        my ($trial_bytes, $prev_last) = (0, -1);
        for my $w (@trial) {
            my $ov = ($prev_last >= 0 && $prev_last == ord(substr($w, 0, 1))) ? 1 : 0;
            $trial_bytes += length($w) - $ov;
            $prev_last = ord(substr($w, -1, 1));
        }
        next if $trial_bytes > $MAX_DICT;

        my $d_bytes = $trial_bytes - scalar(@dict_bytes);
        my $old_sav = 0;
        $old_sav += (length($chosen_words[$_]) - 1) * ($raw_freq{$chosen_words[$_]} // 0) for @subs;

        my $gain = @subs
            ? ((length($cand) - 1) * $raw_freq{$cand} - $old_sav - ($d_bytes > 0 ? $d_bytes : 1))
            : ((length($cand) - 1) * $u_hits - $d_bytes);

        if ($gain > $best_gain) {
            $best_gain   = $gain;
            $best_str    = $cand;
            $replace_idx = @subs ? $subs[0] : -1;
        }
    }

    last if $best_gain <= 2 || $best_str eq '';

    if ($replace_idx >= 0) {
        my $ins = 0;
        @chosen_words = map { index($best_str, $_) >= 0 ? ($ins++ ? () : $best_str) : $_ } @chosen_words;
    } else {
        push @chosen_words, $best_str;
    }

    pack_words_to_dict(@chosen_words);
    rebuild_lookup();

    $covered_mask = "\0" x $tlen;
    my ($cov_b, $tok_c, $p) = (0, 0, 0);
    while ($p < $tlen) {
        if (ord(substr($train_s1, $p, 1)) == 0xFF) {
            $p++;
            next;
        }
        my $hlen  = 0;
        my $max_t = ($tlen - $p < 10) ? ($tlen - $p) : 10;
        for (my $L = $max_t; $L >= 2; $L--) {
            if (exists $tok_for_str{substr($train_s1, $p, $L)}) {
                $hlen = $L;
                last;
            }
        }
        if ($hlen >= 2) {
            substr($covered_mask, $p, $hlen, "\x01" x $hlen);
            $cov_b += $hlen;
            $tok_c++;
            $p += $hlen;
        } else {
            $p++;
        }
    }

    $step++;
    my $est_tot  = (scalar(@raw_bytes) - scalar(@stage1_prep)) + int(($cov_b - $tok_c) * $scale_factor);
    my $step_sav = $est_tot - $cum_saved_est;
    $cum_saved_est = $est_tot;

    my @prev_exp;
    expand_low_byte($_, \@bigram_bytes, \@prev_exp) for unpack("C*", $best_str);

    printf STDERR qq{[%2d] dict=%3d/127B  +%6dB (tot=%7dB)  est=%5.1f%%  %s "%s"\n},
        $step, scalar(@dict_bytes), $step_sav, $cum_saved_est,
        100.0 * (scalar(@raw_bytes) - $cum_saved_est + $HDR_SIZE) / (scalar(@raw_bytes) || 1),
        ($replace_idx >= 0 ? 'UPG' : 'ADD'),
        format_c_str(@prev_exp);
}

# Stage 3: Encode full Stage-1 stream with 127B dictionary
my @encoded;
my $pos = 0;
while ($pos <= $#stage1_prep) {
    my $val = $stage1_prep[$pos];
    if ($val < 0) {
        push @encoded, $ESC, @{$esc_runs[-$val - 1]};
        $pos++;
        next;
    }

    my $matched = 0;
    my $avail   = 0;
    my $max_t   = (scalar(@stage1_prep) - $pos < 10) ? (scalar(@stage1_prep) - $pos) : 10;
    $avail++ while $avail < $max_t && $stage1_prep[$pos + $avail] >= 0;

    for (my $L = $avail; $L >= 2; $L--) {
        my $sub = substr($stage1_str, $pos, $L);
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

my $orig_b = scalar(@raw_bytes);
my $tot_b  = $HDR_SIZE + scalar(@encoded);

printf STDERR "Orig: %d B | Hdr: %d B | Payload: %d B (%.1f%%) | Total: %d B (%.1f%%)\n",
    $orig_b, $HDR_SIZE,
    scalar(@encoded), 100.0 * scalar(@encoded) / ($orig_b || 1),
    $tot_b, 100.0 * $tot_b / ($orig_b || 1);

print STDERR "--- Used High-Bit Dictionary Offsets (0x80..0xFE) ---\n";
for my $off (0 .. $#dict_bytes) {
    my $tok = 0x80 | $off;
    next unless $tok_hits{$tok};

    my @exp;
    expand_low_byte($dict_bytes[$off] & 0x7F, \@bigram_bytes, \@exp);
    for (my $p = $off + 1; $p <= $#dict_bytes; $p++) {
        my $nb = $dict_bytes[$p];
        last if $nb == 0;
        expand_low_byte($nb & 0x7F, \@bigram_bytes, \@exp);
        last if $nb >= 0x80;
    }

    my $indent = ' ' x ($off - ($word_start_for_off[$off] // $off));
    printf STDERR qq{off=%3d (0x%02X) hits=%6d len=%2d : %s"%s"\n},
        $off, $tok, $tok_hits{$tok}, scalar(@exp), $indent, format_c_str(@exp);
}
