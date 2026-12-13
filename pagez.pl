#!/usr/bin/env perl
use strict;
use warnings;
use bytes;

binmode(STDIN);
binmode(STDOUT);
binmode(STDERR);

my $ignore_nl = grep { $_ eq '--nonl' } @ARGV;
local $/;
my $input = <STDIN> // '';
$input =~ tr/\r\n//d if $ignore_nl;

my $ESC    = 0xFF; # 255 = escape prefix for raw byte or full multi-byte UTF-8 sequence
my $CR_MAP = 30;   # 0x1E = \r
my $NL_MAP = 31;   # 0x1F = \n

sub utf8_seq_len {
    my ($b) = @_;
    return 1 if $b < 0x80;
    return 2 if ($b & 0xE0) == 0xC0;
    return 3 if ($b & 0xF0) == 0xE0;
    return 4 if ($b & 0xF8) == 0xF0;
    return 1;
}

my @raw_bytes = unpack("C*", $input);
my @prepared;
my @esc_runs;

my $i = 0;
while ($i <= $#raw_bytes) {
    my $b = $raw_bytes[$i];
    if ($b == 13) {
        push @prepared, $CR_MAP;
        $i++;
    } elsif ($b == 10) {
        push @prepared, $NL_MAP;
        $i++;
    } elsif ($b >= 0x80 || $b == 0 || $b == $CR_MAP || $b == $NL_MAP) {
        my $slen = utf8_seq_len($b);
        $slen = scalar(@raw_bytes) - $i if $i + $slen > scalar(@raw_bytes);
        push @esc_runs, [ @raw_bytes[$i .. $i + $slen - 1] ];
        push @prepared, -$#esc_runs - 1;
        $i += $slen;
    } else {
        push @prepared, $b;
        $i++;
    }
}

# --- Inclusive High-Bit Boundary Dictionary (0x80..0xFE -> offset 0..126) ---
my $MAX_DICT = 127;
my @dict_bytes;
my %tok_for_str;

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
            last if $b >= 0x80; # Inclusive stop: emit this byte, then end entry!
        }
        if (length($s) >= 2) {
            $tok_for_str{$s} //= (0x80 | $start);
        }
    }
}

my $seg_str = '';
for my $v (@prepared) {
    $seg_str .= ($v < 0) ? "\xFF" : chr($v);
}

my %cand_freq;
my $slen_tot = length($seg_str);
for (my $pos = 0; $pos < $slen_tot; $pos++) {
    next if ord(substr($seg_str, $pos, 1)) == 0xFF;
    for my $L (2 .. 12) {
        last if $pos + $L > $slen_tot;
        my $sub = substr($seg_str, $pos, $L);
        last if index($sub, "\xFF") >= 0;
        $cand_freq{$sub}++;
    }
}

my @cands = grep { $cand_freq{$_} >= 3 } keys %cand_freq;
my $covered_mask = "\0" x $slen_tot;

while (scalar(@dict_bytes) < $MAX_DICT && @cands) {
    my ($best_str, $best_gain, $best_cost) = ('', 0, 999);

    for my $cand (@cands) {
        next if exists $tok_for_str{$cand};
        my $clen = length($cand);

        # Check if $cand overlaps the last byte of @dict_bytes (saving 1 byte!)
        my $overlap = (@dict_bytes && (($dict_bytes[-1] & 0x7F) == ord(substr($cand, 0, 1)))) ? 1 : 0;
        my $byte_cost = $clen - $overlap;
        next if scalar(@dict_bytes) + $byte_cost > $MAX_DICT;

        my $gain = ($clen - 1) * $cand_freq{$cand} - $byte_cost;
        if ($gain > $best_gain || ($gain == $best_gain && $byte_cost < $best_cost)) {
            $best_gain = $gain;
            $best_str  = $cand;
            $best_cost = $byte_cost;
        }
    }

    last if $best_gain <= 2 || $best_str eq '';

    my @cbytes = unpack("C*", $best_str);
    if (@dict_bytes && (($dict_bytes[-1] & 0x7F) == $cbytes[0])) {
        $dict_bytes[-1] |= 0x80;
        push @dict_bytes, @cbytes[1 .. $#cbytes];
    } else {
        if (@dict_bytes && $dict_bytes[-1] < 0x80) {
            $dict_bytes[-1] |= 0x80;
        }
        push @dict_bytes, ($cbytes[0] | 0x80), @cbytes[1 .. $#cbytes];
    }
    $dict_bytes[-1] |= 0x80;

    rebuild_lookup();

    my $clen = length($best_str);
    my $search_pos = 0;
    while ((my $hit = index($seg_str, $best_str, $search_pos)) >= 0) {
        if (index(substr($covered_mask, $hit, $clen), "\x01") < 0) {
            substr($covered_mask, $hit, $clen, "\x01" x $clen);
            my $ov_start = ($hit - 11 > 0) ? ($hit - 11) : 0;
            my $ov_end   = $hit + $clen - 1;
            for (my $p = $ov_start; $p <= $ov_end; $p++) {
                for my $L (2 .. 12) {
                    last if $p + $L > $slen_tot;
                    last if $p + $L - 1 < $hit;
                    my $sub = substr($seg_str, $p, $L);
                    last if index($sub, "\xFF") >= 0;
                    $cand_freq{$sub}-- if exists $cand_freq{$sub};
                }
            }
            $search_pos = $hit + $clen;
        } else {
            $search_pos = $hit + 1;
        }
    }
}

# --- Encode @prepared into final byte stream (0..255) ---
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
    my $max_try = ($plen - $pos < 12) ? ($plen - $pos) : 12;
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

# --- Exact 6502-equivalent decoder (Inclusive High-Bit Stop) ---
sub decode_with_dict {
    my ($dict_ref, $enc_ref) = @_;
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
                last if $nb >= 0x80; # Inclusive stop: emit high-bit byte, then finish!
                $off++;
            }
        }
    }
    return @out;
}

my @decoded_bytes = decode_with_dict(\@dict_bytes, \@encoded);

if (scalar(@decoded_bytes) != scalar(@raw_bytes) || pack("C*", @decoded_bytes) ne $input) {
    my $min = @decoded_bytes < @raw_bytes ? @decoded_bytes : @raw_bytes;
    for my $k (0 .. $min - 1) {
        if ($decoded_bytes[$k] != $raw_bytes[$k]) {
            printf STDERR "MISMATCH at byte %d: expected 0x%02X, got 0x%02X\n",
                $k, $raw_bytes[$k], $decoded_bytes[$k];
            last;
        }
    }
    die sprintf("ROUNDTRIP MISMATCH! orig_len=%d decoded_len=%d\n", scalar(@raw_bytes), scalar(@decoded_bytes));
}

# --- Format byte array as C-style string with inline UTF-8 preserved ---
sub format_c_str {
    my (@bytes) = @_;
    my $out = '';
    my $k = 0;
    while ($k <= $#bytes) {
        my $b = $bytes[$k];
        if ($b == 10)      { $out .= '\n'; $k++; }
        elsif ($b == 13)   { $out .= '\r'; $k++; }
        elsif ($b == 9)    { $out .= '\t'; $k++; }
        elsif ($b == 34)   { $out .= '\"'; $k++; }
        elsif ($b == 92)   { $out .= '\\\\'; $k++; }
        elsif ($b >= 32 && $b <= 126) {
            $out .= chr($b);
            $k++;
        } elsif ($b >= 0xC0) {
            my $slen = utf8_seq_len($b);
            $slen = scalar(@bytes) - $k if $k + $slen > scalar(@bytes);
            $out .= pack("C*", @bytes[$k .. $k + $slen - 1]);
            $k += $slen;
        } else {
            $out .= sprintf('\x%02x', $b);
            $k++;
        }
    }
    return $out;
}

my %tok_hits;
for my $b (@encoded) {
    $tok_hits{$b}++ if $b >= 0x80 && $b < $ESC;
}

my $dict_len      = scalar(@dict_bytes);
my $payload_bytes = scalar(@encoded);
my $total_bytes   = 2 + $dict_len + $payload_bytes;
my $orig_bytes    = scalar(@raw_bytes);

printf STDERR "Orig: %d B | Dict: %d B (%d entries+suffixes) | Payload: %d B (%.1f%%) | Total: %d B (%.1f%%)\n",
    $orig_bytes, $dict_len, scalar(keys %tok_for_str),
    $payload_bytes, $orig_bytes ? (100.0 * $payload_bytes / $orig_bytes) : 0,
    $total_bytes, $orig_bytes ? (100.0 * $total_bytes / $orig_bytes) : 0;

print STDERR "--- Used Dictionary Offsets ---\n";
my $entry_start = 0;
for my $off (0 .. $#dict_bytes) {
    my $tok = 0x80 | $off;
    if ($tok_hits{$tok}) {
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

        my $indent = ' ' x ($off - $entry_start);
        printf STDERR "off=%3d (0x%02X) hits=%3d len=%2d : %s\"%s\"\n",
            $off, $tok, $tok_hits{$tok}, scalar(@exp), $indent, format_c_str(@exp);
    }
    $entry_start = $off if $off > 0 && $dict_bytes[$off] >= 0x80;
}
