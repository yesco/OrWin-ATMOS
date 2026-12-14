#!/usr/bin/env perl
use strict;
use warnings;
use bytes;

binmode(STDIN);
binmode(STDOUT);
binmode(STDERR);
STDERR->autoflush(1);

my $ignore_nl  = 0;
my $greedy     = 0; # --greedy: old longest-match parse, counted bigrams
my $squeeze    = 0; # --squeeze: bigrams picked by DP trials on whole file (slow)
my $swap       = 0; # --swap: with --squeeze, retry every slot afterwards
my $reclaim    = 0; # --reclaim: 128 B dict + 64 code slots 0x01..'@' (implies --squeeze)
my $remap      = 0; # --remap: page format 0x02, remapped literals (implies --squeeze)
my $XD         = 0; # -xdict=N: N extra dict bytes, codes 0x01..N
my $LIM        = 0x40; # last table slot code; -xbi: 0x7F
my $xd_search  = 0; # -xdict / -x without N: try N = 0, 8, 16 .. and keep the best
my $file;           # FILE argument, else stdin
my $sample_cap = 65536; # Default 64 KB sample; pass --sample=512k, --sample=2m, or --sample=all

for my $arg (@ARGV) {
    if ($arg eq '--nonl') {
        $ignore_nl = 1;
    } elsif ($arg eq '--reclaim') {
        ($reclaim, $squeeze) = (1, 1);
    } elsif ($arg eq '--greedy') {
        $greedy = 1;
    } elsif ($arg eq '--swap') {
        $swap = 1;
    } elsif ($arg eq '--squeeze') {
        $squeeze = 1;
    } elsif ($arg eq '--remap') {
        $remap = 1;
    } elsif ($arg =~ /^--?xdict(?:=(\d+))?$/) {
        ($remap, $XD, $xd_search) = (1, $1 // 0, !defined $1);
    } elsif ($arg =~ /^--?xbi$/) {
        ($remap, $LIM) = (1, 0x7F);
    } elsif ($arg =~ /^--?x(?:=(\d+))?$/) {
        ($remap, $LIM, $XD, $xd_search) = (1, 0x7F, $1 // 0, !defined $1);
    } elsif ($arg =~ /^--sample=(.+)$/i) {
        my $v = lc($1);
        if ($v eq 'all' || $v eq '0') {
            $sample_cap = 0;
        } elsif ($v =~ /^(\d+)k$/) {
            $sample_cap = $1 * 1024;
        } elsif ($v =~ /^(\d+)m$/) {
            $sample_cap = $1 * 1024 * 1024;
        } elsif ($v =~ /^(\d+)$/) {
            $sample_cap = $1;
        }
    } elsif ($arg !~ /^-/) {
        $file = $arg;
    }
}

$squeeze = 1 if $remap;
die "-xdict=$XD: more than the $LIM slot codes\n" if $XD > $LIM;

# -xdict search: run once per N (0, 8, 16 .. up to the last slot code),
# keep the smallest output. Each run is an ordinary -xdict=N run.
if ($xd_search) {
    my $tmp = ($ENV{TMPDIR} // '/tmp') . "/pagez.$$";
    my $in  = $file;
    if (!defined $in) {
        local $/;
        open(my $fh, '>:raw', "$tmp.in") or die "$tmp.in: $!\n";
        print $fh scalar(<STDIN>) // '';
        close $fh;
        $in = "$tmp.in";
    }
    my @pass = grep { !/^--?(xdict|x)$/ && !(defined $file && $_ eq $file) } @ARGV;
    push @pass, '--xbi' if $LIM == 0x7F;
    my ($best, $best_n);
    for (my $n = 0; $n <= $LIM; $n += 8) {
        my $cmd = join ' ', map { "'$_'" } $^X, $0, @pass, "-xdict=$n", $in;
        system("$cmd > '$tmp.$n' 2> '$tmp.$n.err'") == 0 or die "$cmd failed\n";
        my $sz = -s "$tmp.$n";
        printf STDERR "[xdict %3d] %d B\n", $n, $sz;
        if (!defined $best || $sz < $best) {
            unlink "$tmp.$best_n", "$tmp.$best_n.err" if defined $best_n;
            ($best, $best_n) = ($sz, $n);
        } else {
            unlink "$tmp.$n", "$tmp.$n.err";
        }
    }
    for my $f ("$tmp.$best_n.err", "$tmp.$best_n") {
        local $/;
        open(my $fh, '<:raw', $f) or die "$f: $!\n";
        print { $f =~ /err$/ ? *STDERR : *STDOUT } scalar(<$fh>);
        close $fh;
        unlink $f;
    }
    printf STDERR "best: -xdict=%d\n", $best_n;
    unlink "$tmp.in";
    exit 0;
}

local $/;
my $input;
if (defined $file) {
    open(my $fh, '<:raw', $file) or die "$file: $!\n";
    $input = <$fh> // '';
} else {
    $input = <STDIN> // '';
}

my $ESC         = 0xFF; # 255 = escape prefix for raw byte or multi-byte UTF-8 sequence
my $CR_MAP      = 30;   # 0x1E = \r
my $NL_MAP      = 31;   # 0x1F = \n
my $MAX_DICT    = 127;  # Tokens 0x80..0xFE -> offset 0..126
my $MAX_BIGRAMS = 29;   # Tokens 0x01..0x1D -> 29 pairs of (tokA, tokB) = 58 bytes
my $HDR_SIZE    = 1 + $MAX_DICT + ($MAX_BIGRAMS * 2); # 186 bytes total

# --reclaim format, header 0x01 + 128 B dict + 128 B code table = 257 B:
# - 0xFF ESC, 0x80..0xFE dict tokens (0xFF as token = 1 char, useless)
# - 0x01..0x40: table slot (code - 1), 2 bytes each
#   first byte 0: the code is just itself, else a pair of atoms
# - 0x00, 0x41..0x7F: literal
# - no CR/NL mapping, reclaimed codes in the text are ESC'd
my $RC_DICT  = 128;
my $RC_CODES = 0x40;
my $RC_HDR   = 1 + $RC_DICT + 2 * $RC_CODES;
if ($reclaim) {
    ($MAX_DICT, $MAX_BIGRAMS, $HDR_SIZE) = ($RC_DICT, $RC_CODES, $RC_HDR);
    ($CR_MAP, $NL_MAP) = (-1, -1);
}

# --remap / -xdict / -xbi format, header 0x02 X L, dict, table:
# - 0xFF ESC, 0x80..0xFE dict offsets 0..126
# - 0x01..X: dict offsets 128..127+X (offset 127 has no code)
# - X+1..L: table slot (code - X - 1), 2 bytes each
#   first byte 0: outputs the second byte (remapped literal)
#   else a pair of atoms
# - 0x00, L+1..0x7F: literal
# - chars of 0x01..L either keep a slot or get ESC'd
# Page sized by default: L = '@', 3 + (128 + X) + 2 * (L - X) B.
my $RM_DICT = 128;
if ($remap) {
    ($MAX_DICT, $MAX_BIGRAMS) = ($RM_DICT + $XD, $LIM);
    $HDR_SIZE = 3 + $RM_DICT + $XD + 2 * ($LIM - $XD);
    ($CR_MAP, $NL_MAP) = (-1, -1);
}

# Dict offset <-> token code: 0x80..0xFE, then 0x01..X past 127.
sub tok_code { $_[0] < 127 ? 0x80 | $_[0] : $_[0] == 127 ? 0 : $_[0] - 127 }
sub tok_off  { $_[0] >= 0x80 ? $_[0] & 0x7F : $_[0] + 127 }
sub is_ext   { $_[0] >= 1 && $_[0] <= $XD }

sub utf8_seq_len {
    my ($b) = @_;
    return 1 if $b < 0x80;
    return 2 if ($b & 0xE0) == 0xC0;
    return 3 if ($b & 0xF0) == 0xE0;
    return 4 if ($b & 0xF8) == 0xF0;
    return 1;
}

# Expand a single non-bigram token (either literal < 0x80 or dict offset 0x80..0xFE)
sub expand_atom {
    my ($b, $dict_ref, $out_ref) = @_;
    if ($b == $CR_MAP) {
        push @$out_ref, 13;
    } elsif ($b == $NL_MAP) {
        push @$out_ref, 10;
    } elsif ($b < 0x80 && !is_ext($b)) {
        push @$out_ref, $b;
    } else {
        my $off = tok_off($b);
        my $fb  = $dict_ref->[$off] & 0x7F;
        push @$out_ref, ($fb == $CR_MAP) ? 13 : ($fb == $NL_MAP) ? 10 : $fb;
        $off++;
        while ($off <= $#$dict_ref) {
            my $nb = $dict_ref->[$off];
            my $ch = $nb & 0x7F;
            push @$out_ref, ($ch == $CR_MAP) ? 13 : ($ch == $NL_MAP) ? 10 : $ch;
            last if $nb >= 0x80;
            $off++;
        }
    }
}

# Exact 6502-equivalent decoder: 0x01..0x1D expands TWO atoms (which can be dict tokens!)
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
            expand_atom($bi_ref->[$bi_off],     $dict_ref, \@out);
            expand_atom($bi_ref->[$bi_off + 1], $dict_ref, \@out);
        } else {
            expand_atom($b, $dict_ref, \@out);
        }
    }
    return @out;
}

# --reclaim decoder: codes 0x01..0x40 look up the table first.
sub decode_reclaim {
    my ($dict_ref, $tab_ref, $enc_ref) = @_;
    my @out;
    my $idx = 0;
    while ($idx <= $#$enc_ref) {
        my $b = $enc_ref->[$idx++];
        if ($b == $ESC) {
            my $lead = $enc_ref->[$idx++];
            push @out, $lead;
            for (2 .. utf8_seq_len($lead)) {
                push @out, $enc_ref->[$idx++] if $idx <= $#$enc_ref;
            }
        } elsif ($b >= 1 && $b <= $RC_CODES && $tab_ref->[($b - 1) * 2]) {
            expand_atom($tab_ref->[($b - 1) * 2],     $dict_ref, \@out);
            expand_atom($tab_ref->[($b - 1) * 2 + 1], $dict_ref, \@out);
        } else {
            expand_atom($b, $dict_ref, \@out);
        }
    }
    return @out;
}

# --remap decoder: X and L come from the header.
sub decode_remap {
    my ($dict_ref, $tab_ref, $enc_ref) = @_;
    my @out;
    my $idx = 0;
    while ($idx <= $#$enc_ref) {
        my $b = $enc_ref->[$idx++];
        if ($b == $ESC) {
            my $lead = $enc_ref->[$idx++];
            push @out, $lead;
            for (2 .. utf8_seq_len($lead)) {
                push @out, $enc_ref->[$idx++] if $idx <= $#$enc_ref;
            }
        } elsif ($b > $XD && $b <= $LIM) {
            my ($x, $y) = @$tab_ref[($b - $XD - 1) * 2, ($b - $XD - 1) * 2 + 1];
            if ($x) {
                expand_atom($x, $dict_ref, \@out);
                expand_atom($y, $dict_ref, \@out);
            } else {
                push @out, $y;
            }
        } else {
            expand_atom($b, $dict_ref, \@out);
        }
    }
    return @out;
}

if (length($input) >= 3 && ord(substr($input, 0, 1)) == 0x02) {
    ($CR_MAP, $NL_MAP) = (-1, -1);
    ($XD, $LIM) = unpack("C2", substr($input, 1, 2));
    my $nd       = $RM_DICT + $XD;
    my $nt       = 2 * ($LIM - $XD);
    my @dict_in  = unpack("C*", substr($input, 3, $nd));
    my @tab_in   = unpack("C*", substr($input, 3 + $nd, $nt));
    my @enc_in   = unpack("C*", substr($input, 3 + $nd + $nt));
    my @restored = decode_remap(\@dict_in, \@tab_in, \@enc_in);
    print STDOUT pack("C*", @restored);
    printf STDERR "Decoded %d B -> %d B\n", length($input), scalar(@restored);
    exit 0;
}

if (length($input) >= $RC_HDR && ord(substr($input, 0, 1)) == 0x01) {
    ($CR_MAP, $NL_MAP) = (-1, -1);
    my @dict_in  = unpack("C*", substr($input, 1, $RC_DICT));
    my @tab_in   = unpack("C*", substr($input, 1 + $RC_DICT, 2 * $RC_CODES));
    my @enc_in   = unpack("C*", substr($input, $RC_HDR));
    my @restored = decode_reclaim(\@dict_in, \@tab_in, \@enc_in);
    print STDOUT pack("C*", @restored);
    printf STDERR "Decoded %d B -> %d B\n", length($input), scalar(@restored);
    exit 0;
}

if (length($input) >= $HDR_SIZE && ord(substr($input, 0, 1)) == 0x00) {
    my @dict_in  = unpack("C*", substr($input, 1, $MAX_DICT));
    my @bi_in    = unpack("C*", substr($input, 1 + $MAX_DICT, $MAX_BIGRAMS * 2));
    my @enc_in   = unpack("C*", substr($input, $HDR_SIZE));
    my @restored = decode_stream(\@dict_in, \@bi_in, \@enc_in);
    print STDOUT pack("C*", @restored);
    printf STDERR "Decoded %d B -> %d B\n", length($input), scalar(@restored);
    exit 0;
}

$input =~ tr/\r\n//d if $ignore_nl;
my @raw_bytes = unpack("C*", $input);
my @prepared;
my @esc_runs;
my $seg_str = '';

my $i = 0;
while ($i <= $#raw_bytes) {
    my $b = $raw_bytes[$i];
    if (!$reclaim && !$remap && $b == 13) {
        push @prepared, $CR_MAP;
        $seg_str .= chr($CR_MAP);
        $i++;
    } elsif (!$reclaim && !$remap && $b == 10) {
        push @prepared, $NL_MAP;
        $seg_str .= chr($NL_MAP);
        $i++;
    } elsif ($b >= 0x80 || (!$reclaim && !$remap && $b <= $NL_MAP)) {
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
    my ($s, $cap) = @_;
    return $s if !$cap || length($s) <= $cap;
    my $slices   = 32;
    my $slice_sz = int($cap / $slices) || 1024;
    my $step     = int(length($s) / $slices);
    my $out      = '';
    for my $k (0 .. $slices - 1) {
        $out .= "\xFF" if $k > 0;
        $out .= substr($s, $k * $step, $slice_sz);
    }
    return $out;
}

my $train_str    = make_sample($seg_str, $sample_cap);
my $tlen         = length($train_str);
my $scale_factor = length($seg_str) / ($tlen || 1);

my @dict_bytes;
my %tok_for_str;
my @word_start_for_off;

sub pack_words_to_dict {
    my (@raw_words) = @_;
    @dict_bytes = ();
    @word_start_for_off = ();

    for my $w (@raw_words) {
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
            $s .= chr($b & 0x7F);
            last if $b >= 0x80;
        }
        if (length($s) >= 2 && tok_code($start)) { # offset 127: no code
            $tok_for_str{$s} //= tok_code($start);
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

# Substring counts, one length at a time: a string of length L is only
# counted when both its L-1 prefix and suffix occur >= 3 times (it
# can't occur more often than they do). Same counts for all pool
# candidates, but memory stays small on whole files (--sample=all).
my %raw_freq;
my %prev_lvl;
for my $L (2 .. 12) {
    my %cnt;
    for (my $pos = 0; $pos + $L <= $tlen; $pos++) {
        my $s = substr($train_str, $pos, $L);
        next if index($s, "\xFF") >= 0;
        next if $L > 2 && !(exists $prev_lvl{substr($s, 0, -1)} && exists $prev_lvl{substr($s, 1)});
        $cnt{$s}++;
    }
    delete @cnt{ grep { $cnt{$_} < 3 } keys %cnt };
    last unless %cnt;
    @raw_freq{keys %cnt} = values %cnt;
    %prev_lvl = %cnt;
}
%prev_lvl = ();

my @pool = sort {
    ((length($b) - 1) * $raw_freq{$b}) <=> ((length($a) - 1) * $raw_freq{$a})
        || $a cmp $b # ties: fixed order, not hash order
} keys %raw_freq;
splice(@pool, 800) if @pool > 800;
my %in_pool = map { $_ => 1 } @pool;

sub eval_sample_savings {
    my $mask = "\0" x $tlen;
    my ($cov_b, $tok_c, $p) = (0, 0, 0);
    while ($p < $tlen) {
        if (ord(substr($train_str, $p, 1)) == 0xFF) {
            $p++;
            next;
        }
        my $hlen  = 0;
        my $max_t = ($tlen - $p < 12) ? ($tlen - $p) : 12;
        for (my $L = $max_t; $L >= 2; $L--) {
            if (exists $tok_for_str{substr($train_str, $p, $L)}) {
                $hlen = $L;
                last;
            }
        }
        if ($hlen >= 2) {
            substr($mask, $p, $hlen, "\x01" x $hlen);
            $cov_b += $hlen;
            $tok_c++;
            $p += $hlen;
        } else {
            $p++;
        }
    }
    return ($cov_b - $tok_c, $mask);
}

my $interrupted   = 0;
my @chosen_words;
my $covered_mask  = "\0" x $tlen;
my $cum_saved_est = 0;
my $step          = 0;

$SIG{INT} = sub {
    $interrupted = 1;
    print STDERR "\n[Caught ^C] Stopping search and emitting current best solution...\n";
};

printf STDERR "Training on %d B sample (full: %d B)... Press ^C anytime to finish early.\n",
    $tlen, scalar(@raw_bytes);

while (!$interrupted && scalar(@dict_bytes) < $MAX_DICT) {
    my %ufreq;
    for (my $pos = 0; $pos < $tlen; $pos++) {
        next if ord(substr($train_str, $pos, 1)) == 0xFF || ord(substr($covered_mask, $pos, 1));
        for my $L (2 .. 12) {
            last if $pos + $L > $tlen;
            last if ord(substr($train_str, $pos + $L - 1, 1)) == 0xFF;
            last if ord(substr($covered_mask, $pos + $L - 1, 1));
            my $s = substr($train_str, $pos, $L);
            $ufreq{$s}++ if $in_pool{$s}; # only pool candidates are asked
        }
    }

    my @scored_moves;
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
        my $h_gain = @subs
            ? ((length($cand) - 1) * $raw_freq{$cand} - $old_sav - ($d_bytes > 0 ? $d_bytes : 1))
            : ((length($cand) - 1) * $u_hits - $d_bytes);

        push @scored_moves, [ $h_gain, $cand, \@trial, (@subs ? 1 : 0) ] if $h_gain > 2;
    }

    @scored_moves = sort { $b->[0] <=> $a->[0] || $a->[1] cmp $b->[1] } @scored_moves;
    splice(@scored_moves, 8) if @scored_moves > 8;

    my ($best_move, $best_real_delta, $best_mask) = (undef, 0, undef);
    my $cur_sample_sav = int($cum_saved_est / $scale_factor);

    for my $mv (@scored_moves) {
        pack_words_to_dict(@{$mv->[2]});
        rebuild_lookup();
        my ($new_sav, $new_mask) = eval_sample_savings();
        my $real_delta = $new_sav - $cur_sample_sav;
        if ($real_delta > $best_real_delta) {
            $best_real_delta = $real_delta;
            $best_move       = $mv;
            $best_mask       = $new_mask;
        }
    }

    if (!defined $best_move) {
        pack_words_to_dict(@chosen_words);
        rebuild_lookup();
        last;
    }

    @chosen_words = @{$best_move->[2]};
    pack_words_to_dict(@chosen_words);
    rebuild_lookup();
    $covered_mask = $best_mask;

    $step++;
    my $est_tot  = int(($cur_sample_sav + $best_real_delta) * $scale_factor);
    my $step_sav = $est_tot - $cum_saved_est;
    $cum_saved_est = $est_tot;

    printf STDERR qq{[%2d] dict=%3d/127B  +%6dB (tot=%7dB)  est=%5.1f%%  %s "%s"\n},
        $step, scalar(@dict_bytes), $step_sav, $cum_saved_est,
        100.0 * (scalar(@raw_bytes) - $cum_saved_est + $HDR_SIZE) / (scalar(@raw_bytes) || 1),
        ($best_move->[3] ? 'UPG' : 'ADD'),
        format_c_str(unpack("C*", $best_move->[1]));
}

# --- Pass 1 Encoding: apply 127B dictionary across full input ---
# Greedy longest match is already optimal here: every suffix of a
# dict word is a token, and suffix-closed + unit cost => greedy wins.
# The DP that pays off is the final one, once bigrams join in.
my @stage1_enc;
my $plen = scalar(@prepared);
my $pos = 0;
while ($pos < $plen) {
    my $val = $prepared[$pos];
    if ($val < 0) {
        push @stage1_enc, $val; # Keep negative marker for ESC runs so bigrams never touch ESC bytes
        $pos++;
        next;
    }

    my $matched = 0;
    my $avail   = 0;
    my $max_t   = ($plen - $pos < 12) ? ($plen - $pos) : 12;
    $avail++ while $avail < $max_t && $prepared[$pos + $avail] >= 0;

    for (my $L = $avail; $L >= 2; $L--) {
        my $sub = substr($seg_str, $pos, $L);
        if (exists $tok_for_str{$sub}) {
            push @stage1_enc, $tok_for_str{$sub};
            $pos += $L;
            $matched = 1;
            last;
        }
    }

    if (!$matched) {
        push @stage1_enc, $val;
        $pos++;
    }
}

# --- Pass 2: Pick top 29 token-pair bigrams (0x01..0x1D) over @stage1_enc (INCLUDING dict tokens!) ---
my $s1_tot = scalar(@stage1_enc);
my $s1_step = ($sample_cap && $s1_tot > 65536) ? int($s1_tot / 32) : 1;
my $s1_win  = ($sample_cap && $s1_tot > 65536) ? 2048 : $s1_tot;

my @bi_sample;
if (!$sample_cap || $s1_tot <= 65536) {
    @bi_sample = @stage1_enc;
} else {
    for my $k (0 .. 31) {
        push @bi_sample, -1 if $k > 0;
        push @bi_sample, @stage1_enc[$k * $s1_step .. ($k * $s1_step + $s1_win - 1)];
    }
}

my $bs_len = scalar(@bi_sample);
my @bs_used = (0) x $bs_len;
my @top_pair_keys;
my @top_codes; # output code per pair
my %pair_to_slot;
my %str_for_tok = reverse %tok_for_str;

sub atom_str { $_[0] < 0x80 && !is_ext($_[0]) ? chr($_[0]) : $str_for_tok{$_[0]} }

# Emit byte of a pair: --remap pairs use ids X+1..L, else codes < 0x80.
sub is_pair { $remap ? ($_[0] > $XD && $_[0] <= $LIM) : ($_[0] && $_[0] < 0x80) }

# --squeeze: DP-aware bigram pick on the whole file. Every slot is
# the candidate pair that really saves the most bytes under the
# optimal parse, then a swap pass retries every slot.
#
# - candidates: top $BI_CANDS adjacent atom pairs of the current parse
# - trials are incremental: a bigram change only matters where its
#   string occurs; from there the DP is redone backwards until the
#   cost diff is the same for $win positions, beyond that every
#   cost is just shifted by that diff
# - parse state: @sq_cost, plus step/emit as byte vecs
#   (emit 0 = literal/ESC, 1..29 = bigram slot, 0x80.. = dict token)
my $BI_CANDS  = 24;
my $SWAP_MAX  = $swap && !$reclaim ? 3 : 0; # swap pass rounds (--swap: slow, ~0.05%)

my (@sq_cost, $sq_step, $sq_emit, $dmask, $win);
my (%rm_code_of_char, %rm_char_at, %rm_fin, @rm_tab); # --remap codes and table
my @sq_lit = (1) x 256; # literal cost per char, 2 = ESC'd (--reclaim)

# Best choice at $p for bigram set $by_first; costs right of $p come
# from %$nc, else @sq_cost shifted by $d.
sub sq_eval {
    my ($p, $by_first, $nc, $d) = @_;
    my $ch = substr($seg_str, $p, 1);
    my $nx = $p + 1;
    my ($best, $bl, $be) = ($sq_lit[ord $ch] + ($nc->{$nx} // $sq_cost[$nx] - $d), 1, 0);
    return ($best, $bl, $be) if ord($ch) == 0xFF;
    my $m = vec($dmask, $p, 16);
    for (my $L = 2; $m >> $L; $L++) {
        next unless ($m >> $L) & 1;
        my $x = $p + $L;
        my $c = 1 + ($nc->{$x} // $sq_cost[$x] - $d);
        ($best, $bl, $be) = ($c, $L, $tok_for_str{substr($seg_str, $p, $L)}) if $c <= $best;
    }
    for my $bi (@{$by_first->{$ch} // []}) {
        my ($s, $L, $slot) = @$bi;
        next if $p + $L > $plen || substr($seg_str, $p, $L) ne $s;
        my $x = $p + $L;
        my $c = 1 + ($nc->{$x} // $sq_cost[$x] - $d);
        ($best, $bl, $be) = ($c, $L, $slot) if $c < $best || ($c == $best && $L > $bl);
    }
    return ($best, $bl, $be);
}

sub sq_by_first {
    my %bf;
    push @{$bf{substr($_->[0], 0, 1)}}, $_ for grep { defined } @_;
    return \%bf;
}

sub sq_matches {
    my @at;
    for my $s (@_) {
        my $i = -1;
        push @at, $i while ($i = index($seg_str, $s, $i + 1)) >= 0;
    }
    my %u = map { $_ => 1 } @at;
    return [ sort { $b <=> $a } keys %u ];
}

# Incremental trial: new bigram set, positions where it differs from
# the current one. Returns gain, and the changed region when $keep.
sub sq_trial {
    my ($bis, $starts, $keep) = @_;
    my $bf = sq_by_first(@$bis);
    my (%nc, %ns, %ne);
    my ($d, $low) = (0, $plen);
    for my $q (@$starts) {
        next if $q >= $low;
        my ($run, $last) = (0, undef);
        my $p = $q;
        for (; $p >= 0; $p--) {
            my ($c, $l, $e) = sq_eval($p, $bf, \%nc, $d);
            $nc{$p} = $c;
            ($ns{$p}, $ne{$p}) = ($l, $e) if $keep;
            my $diff = $sq_cost[$p] - $c;
            if (defined $last && $diff == $last) { $run++; } else { ($run, $last) = (1, $diff); }
            last if $run >= $win;
        }
        $low = $p;
        $d   = $last;
    }
    my $gain = exists $nc{0} ? $sq_cost[0] - $nc{0} : $d;
    return $keep ? ($gain, \%nc, \%ns, \%ne) : $gain;
}

sub sq_apply {
    my ($bis, $starts) = @_;
    my ($gain, $nc, $ns, $ne) = sq_trial($bis, $starts, 1);
    my $d = 0;
    for (my $p = $plen - 1; $p >= 0; $p--) {
        if (exists $nc->{$p}) {
            $d = $sq_cost[$p] - $nc->{$p};
            $sq_cost[$p] = $nc->{$p};
            vec($sq_step, $p, 8) = $ns->{$p};
            vec($sq_emit, $p, 8) = $ne->{$p};
        } elsif ($d) {
            $sq_cost[$p] -= $d;
        }
    }
    return $gain;
}

# Top candidate pairs "a,b" of adjacent atoms in the current parse.
sub sq_cands {
    my ($taken) = @_;
    my %pf;
    my $prev = -1;
    for (my $p = 0; $p < $plen; $p += vec($sq_step, $p, 8)) {
        my $e = vec($sq_emit, $p, 8);
        my $ch = ord(substr($seg_str, $p, 1));
        my $a = ($ch == 0xFF || is_pair($e)) ? -1 : $e ? $e : is_ext($ch) ? -1 : $ch;
        $pf{"$prev,$a"}++ if $prev >= 0 && $a >= 0;
        $prev = $a;
    }
    my @c = grep { $pf{$_} >= 4 && !$taken->{$_} } sort { $pf{$b} <=> $pf{$a} || $a cmp $b } keys %pf;
    splice(@c, $BI_CANDS) if @c > $BI_CANDS;
    return (\@c, \%pf);
}

sub sq_bi {
    my ($pk, $slot) = @_;
    my $s = join '', map { atom_str($_) } split /,/, $pk;
    return [ $s, length($s), $slot ];
}

if ($squeeze && !$greedy) {
    my $t0 = time;
    $dmask = "\0" x (2 * $plen);
    my $maxd = 1;
    for my $p (0 .. $plen - 1) {
        next if $prepared[$p] < 0;
        my $max_t = ($plen - $p < 12) ? ($plen - $p) : 12;
        my $m = 0;
        for my $L (2 .. $max_t) {
            last if $prepared[$p + $L - 1] < 0;
            $m |= 1 << $L if exists $tok_for_str{substr($seg_str, $p, $L)};
        }
        vec($dmask, $p, 16) = $m;
    }

    @sq_cost = (0) x ($plen + 1);
    $sq_step = "\0" x $plen;
    $sq_emit = "\0" x $plen;
    $win = 24; # longest bigram: two 12 char atoms
    my %none;
    for (my $p = $plen - 1; $p >= 0; $p--) {
        my ($c, $l, $e) = sq_eval($p, {}, \%none, 0);
        $sq_cost[$p] = $c;
        vec($sq_step, $p, 8) = $l;
        vec($sq_emit, $p, 8) = $e;
    }
    printf STDERR "Bigrams: --squeeze on whole file, no bigrams %d B (%ds)\n", $sq_cost[0], time - $t0;

    my @bis;   # [str, len, slot] per slot-1
    my @pks;   # "a,b" per slot-1

    # --reclaim: codes 0x01..'@', least frequent in the file first.
    # Trial = ESC every use of the code + best candidate pair in its
    # slot. Stop at the first code where that saves nothing.
    if ($reclaim) {
        my @cnt = (0) x 256;
        $cnt[$_]++ for @raw_bytes;
        my @order = sort { $cnt[$a] <=> $cnt[$b] || $a <=> $b } 1 .. $RC_CODES;
        for my $code (@order) {
            last if $interrupted;
            my ($cands, $pf) = sq_cands({ map { $_ => 1 } @pks });
            $sq_lit[$code] = 2;
            my ($best_g, $best_pk, $best_bi) = (0);
            for my $pk (grep { !/^0,/ } @$cands) { # first byte 0 = literal
                my $bi = sq_bi($pk, $code);
                my $g = sq_trial([ @bis, $bi ], sq_matches($bi->[0], chr($code)));
                ($best_g, $best_pk, $best_bi) = ($g, $pk, $bi) if $g > $best_g;
            }
            if (!$best_pk) {
                $sq_lit[$code] = 1;
                printf STDERR "[code %02X] count %d: no pair saves, stop (%ds)\n",
                    $code, $cnt[$code], time - $t0;
                last;
            }
            push @bis, $best_bi;
            push @pks, $best_pk;
            sq_apply(\@bis, sq_matches($best_bi->[0], chr($code)));
            printf STDERR qq{[code %02X %-4s] count %6d -%6dB (total %7dB) "%s" (%ds)\n},
                $code, format_c_str($code), $cnt[$code], $best_g, $sq_cost[0],
                format_c_str(unpack("C*", $best_bi->[0])), time - $t0;
        }
    }

    # --remap: the chars of 0x01..L that occur each need a slot (any
    # slot: remapped), or get ESC'd. Pairs take the free slots. Then,
    # rarest char first: ESC it + best pair in its slot, while that
    # saves bytes. Pairs get ids X+1.. now, their codes at the end.
    if ($remap) {
        my @cnt = (0) x 256;
        $cnt[$_]++ for @raw_bytes;
        my @kept = sort { $cnt[$a] <=> $cnt[$b] || $a <=> $b } grep { $cnt[$_] } 1 .. $LIM;
        my $nfree = ($LIM - $XD) - @kept;
        my $id = $XD + 1;

        # Too many chars for the slots: ESC the rarest
        while ($nfree < 0) {
            my $ch = shift @kept;
            $sq_lit[$ch] = 2;
            sq_apply(\@bis, sq_matches(chr($ch)));
            $nfree++;
            printf STDERR qq{[esc  %02X %-4s] count %6d (total %7dB) no slot\n},
                $ch, format_c_str($ch), $cnt[$ch], $sq_cost[0];
        }

        # Pairs: a free slot, else the rarest char's slot
        while (!$interrupted) {
            my $ch;
            if ($nfree <= 0) {
                last unless @kept;
                $ch = $kept[0];
            }
            my ($cands, $pf) = sq_cands({ map { $_ => 1 } @pks });
            $sq_lit[$ch] = 2 if defined $ch;
            my @esc = defined $ch ? (chr($ch)) : ();
            my ($best_g, $best_pk, $best_bi) = (0);
            for my $pk (grep { !/^0,/ } @$cands) { # first byte 0 = literal
                my $bi = sq_bi($pk, $id);
                my $g = sq_trial([ @bis, $bi ], sq_matches($bi->[0], @esc));
                ($best_g, $best_pk, $best_bi) = ($g, $pk, $bi) if $g > $best_g;
            }
            if (!$best_pk) {
                $sq_lit[$ch] = 1 if defined $ch;
                printf STDERR "[pair %02X] %s: no pair saves, stop (%ds)\n", $id,
                    defined $ch ? sprintf('char %02X count %d', $ch, $cnt[$ch]) : 'free slot', time - $t0;
                last;
            }
            push @bis, $best_bi;
            push @pks, $best_pk;
            sq_apply(\@bis, sq_matches($best_bi->[0], @esc));
            printf STDERR qq{[pair %02X] %-16s -%6dB (total %7dB) "%s" (%ds)\n}, $id,
                defined $ch ? sprintf('esc %02X x%d', $ch, $cnt[$ch]) : 'free slot',
                $best_g, $sq_cost[0], format_c_str(unpack("C*", $best_bi->[0])), time - $t0;
            if (defined $ch) { shift @kept } else { $nfree-- }
            $id++;
        }

        # Codes: kept chars keep their own code when it is a slot, the
        # others (in 0x01..X) and then the pairs take free codes in order.
        my %used;
        my $next = $XD + 1;
        my $take = sub { $next++ while $used{$next}; $used{$next} = 1; $next };
        for my $ch (grep { $_ > $XD } sort { $a <=> $b } @kept) {
            $rm_code_of_char{$ch} = $ch;
            $used{$ch} = 1;
        }
        $rm_code_of_char{$_} = $take->() for grep { $_ <= $XD } sort { $a <=> $b } @kept;
        $rm_fin{$_->[2]} = $take->() for @bis;
        $_->[2] = $rm_fin{$_->[2]} for @bis;
        @rm_tab = map { (0, $_) } $XD + 1 .. $LIM; # unused: the code itself
        @rm_tab[($rm_code_of_char{$_} - $XD - 1) * 2 + 1] = $_ for keys %rm_code_of_char;
        %rm_char_at = reverse %rm_code_of_char;
        for my $k (0 .. $#bis) {
            @rm_tab[($bis[$k][2] - $XD - 1) * 2, ($bis[$k][2] - $XD - 1) * 2 + 1] = split /,/, $pks[$k];
        }
    }

    for my $slot ($reclaim || $remap ? () : (1 .. $MAX_BIGRAMS)) {
        last if $interrupted;
        my ($cands, $pf) = sq_cands({ map { $_ => 1 } @pks });
        my ($best_g, $best_pk, $best_bi) = (0);
        for my $pk (@$cands) {
            my $bi = sq_bi($pk, $slot);
            my $g = sq_trial([ @bis, $bi ], sq_matches($bi->[0]));
            ($best_g, $best_pk, $best_bi) = ($g, $pk, $bi) if $g > $best_g;
        }
        last unless $best_pk;
        push @bis, $best_bi;
        push @pks, $best_pk;
        sq_apply(\@bis, sq_matches($best_bi->[0]));
        printf STDERR qq{[bi %2d] -%6dB (total %7dB, count %6d) "%s" (%ds)\n},
            $slot, $best_g, $sq_cost[0], $pf->{$best_pk},
            format_c_str(unpack("C*", $best_bi->[0])), time - $t0;
    }

    # Swap pass: retry every slot against fresh candidates.
    for my $round (1 .. $SWAP_MAX) {
        my $swaps = 0;
        for my $i (0 .. $#bis) {
            last if $interrupted;
            my ($cands) = sq_cands({ map { $_ => 1 } @pks });
            my ($best_g, $best_pk, $best_bi) = (0);
            for my $pk (@$cands) {
                my $bi = sq_bi($pk, $i + 1);
                my @trial = @bis;
                $trial[$i] = $bi;
                my $g = sq_trial(\@trial, sq_matches($bis[$i][0], $bi->[0]));
                ($best_g, $best_pk, $best_bi) = ($g, $pk, $bi) if $g > $best_g;
            }
            next unless $best_pk;
            my $old = $bis[$i][0];
            $bis[$i] = $best_bi;
            $pks[$i] = $best_pk;
            sq_apply(\@bis, sq_matches($old, $best_bi->[0]));
            $swaps++;
            printf STDERR qq{[swap %d] slot %2d "%s" -> "%s" -%dB (total %7dB) (%ds)\n},
                $round, $i + 1, format_c_str(unpack("C*", $old)),
                format_c_str(unpack("C*", $best_bi->[0])), $best_g, $sq_cost[0], time - $t0;
        }
        last unless $swaps;
    }

    @top_pair_keys = @pks;
    @top_codes     = map { $_->[2] } @bis;
    %pair_to_slot  = map { $pks[$_] => $_ + 1 } 0 .. $#pks;
}

for my $slot ($squeeze && !$greedy ? () : (1 .. $MAX_BIGRAMS)) {
    my %pair_freq;
    for (my $p = 0; $p < $bs_len - 1; $p++) {
        next if $bs_used[$p] || $bs_used[$p + 1];
        my ($a, $b) = ($bi_sample[$p], $bi_sample[$p + 1]);
        next if $a < 0 || $b < 0;
        $pair_freq{"$a,$b"}++;
    }
    my ($best_pk) = sort { $pair_freq{$b} <=> $pair_freq{$a} || $a cmp $b } grep { $pair_freq{$_} >= 4 } keys %pair_freq;
    last unless defined $best_pk;

    push @top_pair_keys, $best_pk;
    $pair_to_slot{$best_pk} = $slot; # 0x01..0x1D

    my ($pa, $pb) = split /,/, $best_pk;
    for (my $p = 0; $p < $bs_len - 1; $p++) {
        if (!$bs_used[$p] && !$bs_used[$p + 1] && $bi_sample[$p] == $pa && $bi_sample[$p + 1] == $pb) {
            $bs_used[$p] = $bs_used[$p + 1] = 1;
            $p++;
        }
    }
}

@top_codes = (1 .. @top_pair_keys) unless @top_codes;

my @bigram_bytes = (0) x ($MAX_BIGRAMS * 2);
for my $k (0 .. $#top_pair_keys) {
    @bigram_bytes[($top_codes[$k] - 1) * 2, ($top_codes[$k] - 1) * 2 + 1] = split /,/, $top_pair_keys[$k];
}

# Apply the 29 token-pair bigrams to emit final stream
my @encoded;
my $e_idx = 0;

if ($remap) {
    # Emit the --squeeze parse: pair ids -> codes, kept chars -> their
    # slot code, ESC'd chars get ESC.
    for (my $p = 0; $p < $plen; $p += vec($sq_step, $p, 8)) {
        my ($e, $v) = (vec($sq_emit, $p, 8), $prepared[$p]);
        if (is_pair($e))         { push @encoded, $rm_fin{$e}; }
        elsif ($e)               { push @encoded, $e; }
        elsif ($v < 0)           { push @encoded, $ESC, @{$esc_runs[-$v - 1]}; }
        elsif ($sq_lit[$v] == 2) { push @encoded, $ESC, $v; }
        else                     { push @encoded, $rm_code_of_char{$v} // $v; }
    }
    $e_idx = scalar(@stage1_enc); # skip the greedy pairing below
} elsif ($reclaim) {
    # Emit the --squeeze parse as is; reclaimed codes as literal get ESC.
    for (my $p = 0; $p < $plen; $p += vec($sq_step, $p, 8)) {
        my ($e, $v) = (vec($sq_emit, $p, 8), $prepared[$p]);
        if ($e)                  { push @encoded, $e; }
        elsif ($v < 0)           { push @encoded, $ESC, @{$esc_runs[-$v - 1]}; }
        elsif ($sq_lit[$v] == 2) { push @encoded, $ESC, $v; }
        else                     { push @encoded, $v; }
    }
    $e_idx = scalar(@stage1_enc); # skip the greedy pairing below
} elsif (!$greedy) {
    # Optimal parse over the full input, all choices cost 1 byte:
    # - literal or ESC run
    # - dict token (2..12 chars)
    # - bigram slot = expansion of its two atoms
    # Backward DP: cost[p] = fewest bytes for prepared[p..end].
    # Ties go to the longer match.
    my %bi_by_first;
    for my $k (0 .. $#top_pair_keys) {
        my $s = join '', map { atom_str($_) } split /,/, $top_pair_keys[$k];
        push @{$bi_by_first{substr($s, 0, 1)}}, [ $s, length($s), $k + 1 ];
    }

    my @cost = (0) x ($plen + 1);
    my @step = (1) x $plen; # chars consumed
    my @emit = (0) x $plen; # byte to emit, 0 = literal/ESC
    for (my $p = $plen - 1; $p >= 0; $p--) {
        my ($best, $bl, $be) = (1 + $cost[$p + 1], 1, 0);
        if ($prepared[$p] >= 0) {
            my $max_t = ($plen - $p < 12) ? ($plen - $p) : 12;
            for my $L (2 .. $max_t) {
                last if $prepared[$p + $L - 1] < 0;
                my $t = $tok_for_str{substr($seg_str, $p, $L)} // next;
                my $c = 1 + $cost[$p + $L];
                ($best, $bl, $be) = ($c, $L, $t) if $c <= $best;
            }
            for my $bi (@{$bi_by_first{substr($seg_str, $p, 1)} // []}) {
                my ($s, $L, $slot) = @$bi;
                next if $p + $L > $plen || substr($seg_str, $p, $L) ne $s;
                my $c = 1 + $cost[$p + $L];
                ($best, $bl, $be) = ($c, $L, $slot) if $c < $best || ($c == $best && $L > $bl);
            }
        }
        $cost[$p] = $best;
        $step[$p] = $bl;
        $emit[$p] = $be;
    }
    for (my $p = 0; $p < $plen; $p += $step[$p]) {
        my $v = $prepared[$p];
        if ($emit[$p])  { push @encoded, $emit[$p]; }
        elsif ($v < 0)  { push @encoded, $ESC, @{$esc_runs[-$v - 1]}; }
        else            { push @encoded, $v; }
    }
    $e_idx = scalar(@stage1_enc); # skip the greedy pairing below
}

while ($e_idx <= $#stage1_enc) {
    my $v = $stage1_enc[$e_idx];
    if ($v < 0) {
        push @encoded, $ESC, @{$esc_runs[-$v - 1]};
        $e_idx++;
    } elsif ($e_idx + 1 <= $#stage1_enc && $stage1_enc[$e_idx + 1] >= 0) {
        my $pk = "$v,$stage1_enc[$e_idx + 1]";
        if (exists $pair_to_slot{$pk}) {
            push @encoded, $pair_to_slot{$pk};
            $e_idx += 2;
        } else {
            push @encoded, $v;
            $e_idx++;
        }
    } else {
        push @encoded, $v;
        $e_idx++;
    }
}

my @padded_dict = @dict_bytes;
push @padded_dict, 0 while scalar(@padded_dict) < $MAX_DICT;
if ($remap) {
    print STDOUT pack("C*", 0x02, $XD, $LIM, @padded_dict, @rm_tab, @encoded);
} else {
    print STDOUT pack("C*", ($reclaim ? 0x01 : 0x00), @padded_dict, @bigram_bytes, @encoded);
}

my %direct_hits;
my %total_dict_hits;
for my $b (@encoded) {
    if (($b >= 0x80 && $b < $ESC) || is_ext($b)) {
        $direct_hits{$b}++;
        $total_dict_hits{$b}++;
    } elsif ($b >= 1 && $b <= $MAX_BIGRAMS) {
        $direct_hits{$b}++;
        my $bi_off = ($b - 1) * 2;
        for my $sub_tok ($bigram_bytes[$bi_off], $bigram_bytes[$bi_off + 1]) {
            $total_dict_hits{$sub_tok}++ if ($sub_tok >= 0x80 && $sub_tok < $ESC) || is_ext($sub_tok);
        }
    }
}

my $orig_b = scalar(@raw_bytes);
my $tot_b  = $HDR_SIZE + scalar(@encoded);

print STDERR "--- Used High-Bit Dictionary Offsets (0x80..0xFE, aligned suffixes) ---\n";
for my $off (0 .. $#dict_bytes) {
    my $tok = tok_code($off);
    next unless $tok && $total_dict_hits{$tok};

    my @exp;
    expand_atom($tok, \@dict_bytes, \@exp);

    my $indent = ' ' x ($off - ($word_start_for_off[$off] // $off));
    my $dir_h  = $direct_hits{$tok} // 0;
    my $tot_h  = $total_dict_hits{$tok} // 0;
    printf STDERR qq{off=%3d (0x%02X) hits=%6d (dir=%6d) len=%2d : %s"%s"\n},
        $off, $tok, $tot_h, $dir_h, scalar(@exp), $indent, format_c_str(@exp);
}

printf STDERR "--- Top Token-Pair Bigrams (0x01..0x%02X) ---\n", $MAX_BIGRAMS;
for my $idx (0 .. $#top_pair_keys) {
    my $slot = $top_codes[$idx];
    next unless $direct_hits{$slot};
    my ($a, $b) = split /,/, $top_pair_keys[$idx];
    my @exp;
    expand_atom($a, \@dict_bytes, \@exp);
    expand_atom($b, \@dict_bytes, \@exp);
    printf STDERR qq{slot=%2d (0x%02X) [0x%02X+0x%02X] hits=%6d len=%2d : "%s"\n},
        $slot, $slot, $a, $b, $direct_hits{$slot}, scalar(@exp), format_c_str(@exp);
}

# Payload byte stats: what an order-0 entropy coder (Huffman) on top
# could still get, and the byte codes the payload never uses.
{
    my @bf = (0) x 256;
    $bf[$_]++ for @encoded;
    my $n = scalar(@encoded) || 1;
    my $h = 0;
    $h -= $_ / $n * log($_ / $n) / log(2) for grep { $_ } @bf;
    my @unused = grep { !$bf[$_] } 0 .. 255;
    my @rare   = grep { $bf[$_] && $bf[$_] < 50 } 0 .. 255;
    printf STDERR "Payload bytes: %d codes used, %d unused, %d rare (<50)\n",
        256 - @unused, scalar(@unused), scalar(@rare);
    printf STDERR "Unused: %s\n", join ' ', map { sprintf '%02X', $_ } @unused;
    printf STDERR "Order-0 entropy: %.3f bits/B -> %d B (%.1f%% of orig) with ideal entropy coding\n",
        $h, $h * $n / 8, 100.0 * ($h * $n / 8 + $HDR_SIZE) / ($orig_b || 1);

    # Frequency table of the output codes, most used first.
    my %pair_at = map { $top_codes[$_] => $_ } 0 .. $#top_codes;
    my $name = sub {
        my ($c) = @_;
        return 'ESC' if $c == $ESC;
        return '=' . format_c_str($rm_char_at{$c}) if exists $rm_char_at{$c};
        my @exp;
        if (exists $pair_at{$c} && ($reclaim ? $bigram_bytes[($c - 1) * 2] : 1)) {
            my ($a, $b) = split /,/, $top_pair_keys[$pair_at{$c}];
            expand_atom($a, \@dict_bytes, \@exp);
            expand_atom($b, \@dict_bytes, \@exp);
        } else {
            expand_atom($c, \@dict_bytes, \@exp);
        }
        my $s = '"' . format_c_str(@exp) . '"';
        return length($s) > 10 ? substr($s, 0, 9) . '>' : $s;
    };
    print STDERR "--- Output code frequencies (code, expansion, count, %) ---\n";
    my @by = sort { $bf[$b] <=> $bf[$a] || $a <=> $b } grep { $bf[$_] } 0 .. 255;
    for my $k (0 .. $#by) {
        my $c = $by[$k];
        printf STDERR "%02X %-10s %7d %5.2f%%%s", $c, $name->($c), $bf[$c], 100.0 * $bf[$c] / $n,
            ($k % 4 == 3 || $k == $#by) ? "\n" : "  ";
    }

    # --huff estimate: Huffman over the output codes. Table = 256
    # code lengths as nibbles (128 B). Restarts pad to a byte boundary
    # (avg 4 bits) so decoding can start there: every 256 codes, or
    # every row (input NUL, else NL).
    my @q = map { [ $bf[$_], [$_] ] } grep { $bf[$_] } 0 .. 255;
    my @len = (0) x 256;
    while (@q > 1) {
        @q = sort { $a->[0] <=> $b->[0] || $a->[1][0] <=> $b->[1][0] } @q;
        my ($x, $y) = splice(@q, 0, 2);
        $len[$_]++ for @{$x->[1]}, @{$y->[1]};
        push @q, [ $x->[0] + $y->[0], [ @{$x->[1]}, @{$y->[1]} ] ];
    }
    my $bits = 0;
    $bits += $bf[$_] * $len[$_] for 0 .. 255;
    my ($maxl) = sort { $b <=> $a } @len;
    my $huff = int(($bits + 7) / 8) + 128;
    my $rows = grep { $_ == 0 } @raw_bytes;
    my $rsep = 'NUL';
    ($rows, $rsep) = (scalar(grep { $_ == 10 } @raw_bytes), 'NL') unless $rows;
    my $pct = sub { 100.0 * ($_[0] + $HDR_SIZE) / ($orig_b || 1) };
    my $blk = int(($n + 255) / 256);
    printf STDERR "--huff estimate: %.1f%% -> %.1f%% (restart every 256 codes: %.1f%%%s)"
        . " %.2f bits/code, max len %d%s\n",
        $pct->($n), $pct->($huff), $pct->($huff + $blk / 2),
        $rows ? sprintf(', every %s: %.1f%%', $rsep, $pct->($huff + $rows / 2)) : ', no rows',
        $bits / $n, $maxl, $maxl > 15 ? ' (needs length limit)' : '';
}

printf STDERR "Orig: %d B | Hdr: %d B | Payload: %d B (%.1f%%) | Total: %d B (%.1f%%)\n",
    $orig_b, $HDR_SIZE,
    scalar(@encoded), 100.0 * scalar(@encoded) / ($orig_b || 1),
    $tot_b, 100.0 * $tot_b / ($orig_b || 1);

