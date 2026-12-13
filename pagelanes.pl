# pagelanes - "fastlanes" for 6502



$verbose = 1;


@last = ();

$totoaq = 0;
$totbytes = 0;
$rows = 0;

my @all_stream;

my @col_streams;   # Per-column encoded arrayrefs
my @col_raw_len;   # Per-column uncompressed byte totals
my @all_stream;    # Global encoded arrayref
my $all_raw_len = 0;

my $PRIMER = join('', qw(
    http s:/ /ww w.c om .or g .ne t
    the and ing ion tio ent for men ter
    ere her tha was hat his you ver all
    wit not are com pro con per dis
));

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

	    if ($verbose) {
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
	    }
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

use strict;
use warnings;
use Encode qw(encode_utf8);

# Appends $str (with \0 terminator) to @$enc_stream.
# Returns ALL newly emitted encoded bytes (0..255), even if > 128 bytes.
# Keeps @$enc_stream bounded to $max_span entries while guaranteeing no transitive
# back-reference chain ever points earlier than $max_span bytes behind the current cursor.

#sub encode_rel_bpe_bounded {
sub encode_rel_bpe {
    my ($str, $enc_stream, $max_span) = @_;
    $enc_stream //= [];
    $max_span   //= 255; # Safe for a single 256-byte 6502 page buffer!

    my $raw     = encode_utf8($str) . "\0";
    my $raw_len = length($raw);
    my $pos     = 0;
    my @newly_emitted; # Collects ALL bytes emitted for this call (unbounded length)

    while ($pos < $raw_len) {
        # Base index of element 0 in @$enc_stream (stored in $enc_stream->[0][3] if trimmed)
        my $base_idx    = @$enc_stream ? $enc_stream->[0][3] : 0;
        my $cur_abs_idx = $base_idx + scalar(@$enc_stream);
        my $rem         = substr($raw, $pos);

        my $best_len    = 0;
        my $best_offset = 0;
        my $best_min_dep = $cur_abs_idx;

        # Search backwards up to 127 encoded slots for any 2-token pair (j, j+1)
        my $arr_len = scalar(@$enc_stream);
        my $min_j   = ($arr_len - 127 > 0) ? ($arr_len - 127) : 0;

        for (my $j = $arr_len - 2; $j >= $min_j; $j--) {
            # Skip escape prefix (255) and escaped literal byte
            next if $enc_stream->[$j][0] == 255;
            next if $j > 0 && $enc_stream->[$j - 1][0] == 255;
            next if $enc_stream->[$j + 1][0] == 255;

            # Transitive dependency check: ensure entire recursive expansion stays within $max_span
            my $dep1 = $enc_stream->[$j][2];
            my $dep2 = $enc_stream->[$j + 1][2];
            my $min_dep = ($dep1 < $dep2) ? $dep1 : $dep2;
            next if ($cur_abs_idx - $min_dep) > $max_span;

            my $pair_exp = $enc_stream->[$j][1] . $enc_stream->[$j + 1][1];
            my $plen     = length($pair_exp);

            if ($plen > $best_len && $plen <= length($rem) && substr($rem, 0, $plen) eq $pair_exp) {
                $best_len     = $plen;
                $best_offset  = $arr_len - $j; # 2..127 encoded bytes back
                $best_min_dep = $min_dep;
            }
        }

        if ($best_len >= 2) {
            my $ref_tok     = 127 + $best_offset;
            my $matched_str = substr($raw, $pos, $best_len);
            push @$enc_stream, [ $ref_tok, $matched_str, $best_min_dep, $cur_abs_idx ];
            push @newly_emitted, $ref_tok;
            $pos += $best_len;
        } else {
            my $ch = substr($raw, $pos, 1);
            my $b  = ord($ch);
            if ($b >= 128) {
                push @$enc_stream, [ 255, "", $cur_abs_idx, $cur_abs_idx ];
                push @$enc_stream, [ $b, $ch, $cur_abs_idx + 1, $cur_abs_idx + 1 ];
                push @newly_emitted, 255, $b;
            } else {
                push @$enc_stream, [ $b, $ch, $cur_abs_idx, $cur_abs_idx ];
                push @newly_emitted, $b;
            }
            $pos += 1;
        }

        # Trim oldest entries beyond $max_span + 1 so memory stays strictly O(1)
        if (scalar(@$enc_stream) > $max_span + 1) {
            splice(@$enc_stream, 0, scalar(@$enc_stream) - ($max_span + 1));
        }
    }

    return @newly_emitted; # Always returns ALL bytes generated for this string, even if > 128!
}

# Helper to create a stream pre-seeded with $PRIMER_84
sub init_primed_stream {
    my ($primer) = @_;
    my @s;
    my $idx = 0;
    for my $ch (split //, $primer) {
        push @s, [ ord($ch), $ch, $idx, $idx ];
        $idx++;
    }
    return \@s;
}

# Appends $str (plus optional trailing \0) to @$enc_stream.
# Each entry in @$enc_stream is [ $encoded_byte, $expanded_raw_str ].
# Returns the newly emitted encoded bytes (0..255) for this string.
sub encode_rel_bpe_exact {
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
