# pagelanes - "fastlanes" for 6502





@last = ();

$totoaq = 0;
$totbytes = 0;
$rows = 0;

my @all_stream;

my @col_streams;   # Per-column encoded arrayrefs
my @col_raw_len;   # Per-column uncompressed byte totals
my @all_stream;    # Global encoded arrayref
my $all_raw_len = 0;

while(<>) {
    $rows++;

    my @col_stream;
    
    local($empty,$null,$up,  $inc,$int,$str, $char,$oaq,$w28k, $zero,$slen)
	= (0,0,0, 0,0,0, 0,0,0, 0,0);
    @s_enc = [];
    
    $len       = length($_);
    $totbytes += $len;
    
    chomp;
    
    @cols = split(/\|/);

    $w = $#cols;
    for $i (0..$w) {
	local($c, $l) = ($cols[$i], $last[$i]);

	if ($c eq $l) { $up++; next; }
	if ($c eq "") { $empty++; next; }
	if ($c eq "null" || $c eq "NULL") { $null++; next; }
	# - numnbers
	if ($c =~ /^[-+]?[0123456789\.eE+-]+$/) { $oaq+= 5; next; }
	elsif ($c =~ /^[-+]?\d+$/) {
	    $c = 0+$c;

	    if ($c == 0)                   { $zero++; }
	    if ($c == 1+$l)                { $inc++; }

	    $int++;

	    if ($c >= 0 && $c < 256)       { $char++; }

	    if ($c >= -1 && $c < 128)      { $oaq++; next; }
	    elsif ($c >= 128 && $c < (255-16)*256) {
		$w28k++;
		$oaq += 2;
		next;
	    } else {
		$oaq += 1 + int(length($c)/2.3); # approx bytes
		next;
	    }
	}
	else {


	    $str++;
	    $slen    += length($c) + 1;
	    $stotlen += length($c) + 1;

	    $c .= "\0";
	    $raw_bytes = length($c);

	    my @c_enc = encode_rel_bpe($c, []);
	    
	    $col_streams[$i] //= [];
	    my @col_enc = encode_rel_bpe($c, $col_streams[$i]);
	    my @all_new = encode_rel_bpe($c, \@all_stream);

	    # Charge the per-column compressed size (plus 1B length prefix if needed) to $oaq
	    $oaq += scalar(@col_enc);

	    # Track cumulative byte totals BEFORE resetting any 256-byte page buffer
	    $col_raw_len[$i] += $raw_bytes;
	    $col_enc_len[$i] += scalar(@col_enc);
	    $all_raw_len     += $raw_bytes;
	    $all_enc_len     += scalar(@all_new);

	    printf("-- %4d => %4d %+4d %+4d (col=%d %4.1f%% all=%d %4.1f%%) --- %s\n",
		   $raw_bytes,
		   scalar(@c_enc),
		   scalar(@col_enc),
		   scalar(@all_new),

		   $col_enc_len[$i],
		   100.0 * $col_enc_len[$i] / $col_raw_len[$i],
		   
		   $all_enc_len,
		   100.0 * $all_enc_len / $all_raw_len,

		   $c);

	    # Reset the 256-byte sliding window AFTER logging stats
	    $col_streams[$i] = [] if scalar(@{$col_streams[$i]}) > 256;

	}
    }
	
    $bitmaps = 0; $BITSIZE = 2 + int(($w+7)/8);
    
    # empty per type maybe is mapped to "" or 0 or NULL
    # we don't know.
    if ($empty > $BITSIZE) { $bitmaps++; }
    else { $oaq += 2 + $empty; }

    if ($up > $BITSIZE) { $bitmaps++; }
    else { $oaq += 2 + $up; }

    if ($null > $BITSIZE) { $bitmaps++; }
    else { $oaq += 2 + $null; }

    if ($zero > $BITSIZE) { $oaq -= $zero; $bitmaps++; }
    else { $oaq += 2; } # counted already

    # 2 bitmaps ==> 4 states...
    if ($bitmaps > 0) { $oaq += $BITSIZE; }
    if ($bitmaps > 2) { $oaq += $BITSIZE; }
    if ($bitmaps > 4) { $oaq += $BITSIZE; }
    if ($bitmaps > 8) { $oaq += $BITSIZE; }
    if ($bitmaps >16) { $oaq += $BITSIZE; }

    $totoaq += $oaq;

    printf("%3d : oaq=%3d c%3d w28k=%3d \"\"%3d ^%3d, ~%3d z%3d i%3d #%3d s%3d (%3d B)\n",
	   $len, $oaq, $char, $w28k, $empty, $up, $null, $zero, $inc, $int, $str, $slen);
    
    @last = @cols;
}

printf("===== TOT OAQ: %d rows=$rows bytes/row=%3.1f  %2.3f%% (/%d)\n", 
                      $totoaq,       $totoaq/$rows,   100*$totoaq/$totbytes, $totbytes);



# ----------------
use strict;
use warnings;
use Encode qw(encode_utf8);

sub str_to_bytes {
    my ($str) = @_;
    return unpack("C*", encode_utf8($str));
}

use strict;
use warnings;
use Encode qw(encode_utf8);

# Appends $str (plus optional trailing \0) to @$enc_stream.
# Each entry in @$enc_stream is [ $encoded_byte, $expanded_raw_str ].
# Returns the newly emitted encoded bytes (0..255) for this string.
sub encode_rel_bpe {
    my ($str, $enc_stream) = @_;
    $enc_stream //= [];

    my $raw = encode_utf8($str) . "\0";
    my $start_idx = scalar(@$enc_stream);
    my $raw_len   = length($raw);
    my $pos       = 0;

    while ($pos < $raw_len) {
        my $cur_enc_idx = scalar(@$enc_stream);
        my $rem = substr($raw, $pos);

        my $best_len = 0;
        my $best_offset = 0;

        # Search backwards up to 127 encoded slots for any 2-token pair (j, j+1)
        # whose combined expansion matches the start of $rem
        my $min_j = ($cur_enc_idx - 127 > 0) ? ($cur_enc_idx - 127) : 0;

        for (my $j = $cur_enc_idx - 2; $j >= $min_j; $j--) {
            # Do not start on an escape prefix (255) or the escaped byte right after it
            next if $enc_stream->[$j][0] == 255;
            next if $j > 0 && $enc_stream->[$j - 1][0] == 255;
            next if $enc_stream->[$j + 1][0] == 255;

            my $pair_exp = $enc_stream->[$j][1] . $enc_stream->[$j + 1][1];
            my $plen = length($pair_exp);

            if ($plen > $best_len && $plen <= length($rem) && substr($rem, 0, $plen) eq $pair_exp) {
                $best_len    = $plen;
                $best_offset = $cur_enc_idx - $j; # 2..127 encoded positions back
            }
        }

        if ($best_len >= 2) {
            # Emit 1 back-reference token (129..254) representing both tokens
            my $ref_tok = 127 + $best_offset;
            my $matched_str = substr($raw, $pos, $best_len);
            push @$enc_stream, [ $ref_tok, $matched_str ];
            $pos += $best_len;
        } else {
            # Emit 1 literal byte (or 255 + literal if >= 128)
            my $ch = substr($raw, $pos, 1);
            my $b  = ord($ch);
            if ($b >= 128) {
                push @$enc_stream, [ 255, "" ], [ $b, $ch ];
            } else {
                push @$enc_stream, [ $b, $ch ];
            }
            $pos += 1;
        }
    }

    # Return just the encoded byte integers for this string
    return map { $_->[0] } @$enc_stream[$start_idx .. $#$enc_stream];
}


# Appends $str to @$enc_stream, collapsing pairs strictly at the encoded frontier
# so existing back-reference offsets in @$enc_stream never shift.

sub wrong_encode_rel_bpe_frontier {
    my ($str, $enc_stream) = @_;
    $enc_stream //= [];

    my $start_pos = scalar(@$enc_stream);
    my @raw = str_to_bytes($str);

    for my $b (@raw) {
        if ($b >= 128) {
            push @$enc_stream, 255, $b;
        } else {
            push @$enc_stream, $b;
        }

        # Repeatedly collapse the last 2 encoded tokens if that exact 2-token pair
        # exists within 2..127 ENCODED positions behind the pair's start index
        while (scalar(@$enc_stream) >= 4) {
            my $pair_pos = scalar(@$enc_stream) - 2;

            # Do not merge if either token is an escape byte (255) or an escaped literal
            last if $enc_stream->[$pair_pos] == 255 || $enc_stream->[$pair_pos + 1] == 255;
            last if $pair_pos > 0 && $enc_stream->[$pair_pos - 1] == 255;

            my ($t1, $t2) = ($enc_stream->[$pair_pos], $enc_stream->[$pair_pos + 1]);
            my $min_j = ($pair_pos - 127 > 0) ? ($pair_pos - 127) : 0;
            my $found = -1;

            for (my $j = $pair_pos - 2; $j >= $min_j; $j--) {
                next if $enc_stream->[$j] == 255;
                next if $j > 0 && $enc_stream->[$j - 1] == 255;
                if ($enc_stream->[$j] == $t1 && $enc_stream->[$j + 1] == $t2) {
                    $found = $j;
                    last;
                }
            }

            last if $found < 0;

            my $offset = $pair_pos - $found; # Exact distance in ENCODED bytes (2..127)
            pop @$enc_stream;
            pop @$enc_stream;
            push @$enc_stream, 127 + $offset; # Emits 129..254
        }
    }

    return @$enc_stream[$start_pos .. $#$enc_stream];
}
