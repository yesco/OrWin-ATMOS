# pagelanes - "fastlanes" for 6502

@last = ();

$totoaq = 0;
$totbytes = 0;
$rows = 0;

while(<>) {
    $rows++;
    
    local($empty,$null,$up,  $inc,$int,$str, $char,$oaq,$w28k, $zero,$slen)
	= (0,0,0, 0,0,0, 0,0,0, 0,0);
    
    $len = length($_);
    $totbytes += $len;
    
    chomp;
    
    @cols = split(/\|/);

    $w = $#cols;
    for $i (0..$w) {
	local($c, $l) = ($cols[$i], $last[$i]);

	if ($c eq $l) { $up++; next; }
	if ($c eq "") { $empty++; next; }
	if ($c eq "null" || $c eq "NULL") { $null++; next; }
	if ($c =~ /^[-+]?\d+$/) {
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
	    $slen += length($c) + 1;
 	    $oaq += length($c) + 2;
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

    printf("%3d : oaq=%3d c%3d w28k=%3d \"\"%3d ^%3d, ~%3d z%3d i%3d #%3d s%3d (%3dB)\n",
	   $len, $oaq, $char, $w28k, $empty, $up, $null, $zero, $inc, $int, $str, $slen);
    
    @last = @cols;
}

printf("===== TOT OAQ: %d rows=$rows bytes/row=%3.1f  %2.3f%% (/%d)\n", 
                      $totoaq,       $totoaq/$rows,   100*$totoaq/$totbytes, $totbytes);
