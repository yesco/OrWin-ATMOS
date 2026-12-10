#!/usr/bin/env perl
use strict;
use warnings;
use Getopt::Long;
use File::Basename;

# ------------------------------------------------------------------
# Options
# ------------------------------------------------------------------
my $verbose       = 0;
my $show_extracts = 1;

GetOptions(
    "v|verbose"   => \$verbose,
    "no-extracts" => sub { $show_extracts = 0 },
) or die "Usage: $0 [--verbose] [--no-extracts] file1 [file2 ...]\n";

@ARGV or die "Usage: $0 [--verbose] [--no-extracts] file1 [file2 ...]\n";

# ------------------------------------------------------------------
# Global stats
# ------------------------------------------------------------------
my %stats = (
    files               => 0,
    functions           => 0,
    closures            => 0,
    constants_number    => 0,
    constants_string    => 0,
    constants_char      => 0,
    printf_first_string => 0,
    width_1byte         => 0,
    width_2byte         => 0,
    width_4byte         => 0,
    width_8byte         => 0,
    width_other         => 0,
);

my @all_functions;
my @all_closures;

# Use hashes to track unique values + keep original order for extracts
my %seen_numbers;
my @all_numbers;          # unique, in order of first appearance
my %seen_strings;
my @all_strings;
my %seen_chars;
my @all_chars;
my %seen_printf_strings;
my @printf_strings;

# ------------------------------------------------------------------
# Width classification
# ------------------------------------------------------------------
sub classify_width {
    my ($val) = @_;

    # Float / scientific notation
    if ($val =~ /[eE.]/) {
        $stats{width_other}++;
        return;
    }

    if ($val >= -128 && $val <= 255) {
        $stats{width_1byte}++;
    }
    elsif ($val >= -32768 && $val <= 65535) {
        $stats{width_2byte}++;
    }
    elsif ($val >= -2147483648 && $val <= 4294967295) {
        $stats{width_4byte}++;
    }
    elsif ($val >= -9223372036854775808 && $val <= 18446744073709551615) {
        $stats{width_8byte}++;
    }
    else {
        $stats{width_other}++;
    }
}

# ------------------------------------------------------------------
# Normalize integer token to hex
# ------------------------------------------------------------------
sub to_hex {
    my ($tok) = @_;

    # Remove C / JS type suffixes (u, l, ul, ull, f, ...)
    $tok =~ s/[uUlLfF]+$//;

    if ($tok =~ /^0[xX]([0-9a-fA-F]+)$/) {
        return "0x" . lc($1);
    }
    if ($tok =~ /^0[bB]([01]+)$/) {
        my $dec = oct("0b$1");
        return sprintf("0x%x", $dec);
    }
    if ($tok =~ /^0([0-7]+)$/) {          # octal
        my $dec = oct($tok);
        return sprintf("0x%x", $dec);
    }
    if ($tok =~ /^-?\d+$/) {
        my $n = $tok + 0;
        return $n < 0 ? sprintf("-0x%x", -$n) : sprintf("0x%x", $n);
    }

    # Float or other – leave unchanged
    return $tok;
}

# ------------------------------------------------------------------
# Language detection
# ------------------------------------------------------------------
sub guess_language {
    my ($file, $src) = @_;
    my $ext = lc( (fileparse($file, qr/\.[^.]*/))[2] // "" );

    return "c"      if $ext =~ /^\.(c|h|cpp|cc|cxx|hpp)$/;
    return "js"     if $ext =~ /^\.(js|jsx|ts|tsx|mjs|cjs)$/;
    return "pascal" if $ext =~ /^\.(pas|pp|p|dpr)$/;
    return "lisp"   if $ext =~ /^\.(lisp|lsp|cl|scm|ss|clj|cljs|el)$/;

    # Content-based fallback
    return "lisp"   if $src =~ /^\s*\(/m && $src =~ /\b(?:defun|lambda|defmacro)\b/i;
    return "pascal" if $src =~ /\b(?:program|unit|function|procedure)\b/i && $src =~ /;\s*$/m;
    return "js"     if $src =~ /\b(?:function|const|let|var|=>)\b/;
    return "c";
}

# ------------------------------------------------------------------
# Process one source file
# ------------------------------------------------------------------
sub process_file {
    my ($file) = @_;

    open my $fh, "<", $file or do {
        warn "Cannot open $file: $!\n";
        return;
    };
    local $/;
    my $src = <$fh>;
    close $fh;

    $stats{files}++;
    my $lang = guess_language($file, $src);
    print "=== $file  (detected: $lang) ===\n" if $verbose;

    # ------------------------------------------------------------------
    # Functions & closures
    # ------------------------------------------------------------------
    if ($lang eq "c" || $lang eq "js") {
        # Classic C / C++ style function definitions
        while ($src =~ /
            (?:^|\n)\s*
            (?:(?:static|inline|extern|const|unsigned|signed|long|short|
                 struct\s+\w+|enum\s+\w+|union\s+\w+)\s+)*
            (?:void|int|char|short|long|float|double|bool|size_t|ssize_t|
               uint\d+_t|int\d+_t|[\w:]+)
            \s+
            (\w+)\s*
            \([^;{]*\)\s*
            (?:const\s*)?
            \{
        /gmx) {
            push @all_functions, "$file:$1";
            $stats{functions}++;
        }

        # JS function declarations
        while ($src =~ /\bfunction\s+(\w+)\s*\(/g) {
            push @all_functions, "$file:$1";
            $stats{functions}++;
        }

        # Arrow functions / function expressions → treat as closures
        while ($src =~ /
            (?:const|let|var)\s+(\w+)\s*=\s*(?:async\s*)?\([^)]*\)\s*=>\s*\{
        /gx) {
            push @all_closures, "$file:arrow:$1";
            $stats{closures}++;
        }
        while ($src =~ /
            (?:const|let|var)\s+(\w+)\s*=\s*(?:async\s*)?function\s*\(
        /gx) {
            push @all_closures, "$file:func-expr:$1";
            $stats{closures}++;
        }
    }
    elsif ($lang eq "pascal") {
        while ($src =~ /
            \b(?:function|procedure)\s+(\w+)\s*(?:\([^;]*\))?\s*(?::\s*\w+)?\s*;
        /gix) {
            push @all_functions, "$file:$1";
            $stats{functions}++;
        }
    }
    elsif ($lang eq "lisp") {
        while ($src =~ /
            \(\s*(?:defun|defmacro|defmethod|defgeneric|define|def\w*)\s+([^\s()]+)
        /gix) {
            push @all_functions, "$file:$1";
            $stats{functions}++;
        }
        while ($src =~ /\(\s*(?:lambda|λ|fn|function)\s*/gix) {
            push @all_closures, "$file:lambda";
            $stats{closures}++;
        }
    }

    # ------------------------------------------------------------------
    # printf-family first string argument (count separately, ignore later)
    # ------------------------------------------------------------------
    my %printf_string_pos;

    while ($src =~ /
        \b((?:[fs]|v|sn)?printf|printk|dprintf|asprintf|vasprintf)\s*\(\s*
        ("(?:\\.|[^"\\])*")
    /gx) {
        my $str = $2;
        $stats{printf_first_string}++;
        $printf_string_pos{ pos($src) - length($str) } = 1;

        unless ($seen_printf_strings{$str}++) {
            push @printf_strings, $str;
        }
    }

    # ------------------------------------------------------------------
    # Numeric constants
    # ------------------------------------------------------------------
    while ($src =~ /
        (?<![\w.])
        (
            -?
            (?:
                0[xX][0-9a-fA-F]+
              | 0[bB][01]+
              | 0[0-7]+
              | \d+\.\d*(?:[eE][+-]?\d+)?
              | \d+[eE][+-]?\d+
              | \d+
            )
            [uUlLfF]*
        )
        (?![\w.])
    /gx) {
        my $tok = $1;
        my $hex = to_hex($tok);
        $stats{constants_number}++;

        unless ($seen_numbers{$hex}++) {
            push @all_numbers, $hex;
        }

        # Prepare pure number for width classification
        my $num = $tok;
        $num =~ s/[uUlLfF]+$//;

        if ($num =~ /^0[xX]/) {
            $num = hex($num);
        }
        elsif ($num =~ /^0[bB]/) {
            $num = oct($num);
        }
        elsif ($num =~ /^0[0-7]/) {
            $num = oct($num);
        }
        else {
            $num = $num + 0;
        }
        classify_width($num);
    }

    # ------------------------------------------------------------------
    # Character constants
    # ------------------------------------------------------------------
    while ($src =~ /
        (?<![\w])
        ('(?:\\['"?\\abfnrtv]|\\x[0-9a-fA-F]+|\\[0-7]{1,3}|.)')
    /gx) {
        my $ch = $1;
        $stats{constants_char}++;
        $stats{width_1byte}++;          # chars treated as 1-byte

        unless ($seen_chars{$ch}++) {
            push @all_chars, $ch;
        }
    }

    # ------------------------------------------------------------------
    # String literals (skip ones already recorded as printf first args)
    # ------------------------------------------------------------------
    pos($src) = 0;
    while ($src =~ /("(?:\\.|[^"\\])*")/g) {
        my $str = $1;
        my $pos = pos($src) - length($str);
        next if $printf_string_pos{$pos};

        $stats{constants_string}++;
        unless ($seen_strings{$str}++) {
            push @all_strings, $str;
        }
    }

    # Extra Pascal long strings written with single quotes
    if ($lang eq "pascal") {
        while ($src =~ /('(?:''|[^']){2,}')/g) {
            my $str = $1;
            $stats{constants_string}++;
            unless ($seen_strings{$str}++) {
                push @all_strings, $str;
            }
        }
    }
}

# ------------------------------------------------------------------
# Main
# ------------------------------------------------------------------
for my $f (@ARGV) {
    process_file($f);
}

# ------------------------------------------------------------------
# Report – extracts first, summary at the very end
# ------------------------------------------------------------------
if ($show_extracts) {
    print "\n-------------------- Extracts --------------------\n";

    if (@all_functions) {
        print "Functions:\n";
        print "  $_\n" for @all_functions;
    }
    if (@all_closures) {
        print "Closures:\n";
        print "  $_\n" for @all_closures;
    }
    if (@all_numbers) {
        print "Numbers (hex-normalized, unique):\n";
        print "  $_\n" for @all_numbers;
    }
    if (@all_chars) {
        print "Chars (unique):\n";
        print "  $_\n" for @all_chars;
    }
    if (@all_strings) {
        print "Strings (unique):\n";
        print "  $_\n" for @all_strings;
    }
    if (@printf_strings) {
        print "printf-family first strings (unique, counted separately):\n";
        print "  $_\n" for @printf_strings;
    }
}

print "\n==================== SUMMARY ====================\n";
print "Files processed:                 $stats{files}\n";
print "Functions defined:               $stats{functions}\n";
print "Closures detected:               $stats{closures}\n";
print "\nConstants (total occurrences / unique values):\n";
print "  Numeric:                       $stats{constants_number} / " . scalar(@all_numbers) . "\n";
print "  String:                        $stats{constants_string} / " . scalar(@all_strings) . "\n";
print "  Character:                     $stats{constants_char} / " . scalar(@all_chars) . "\n";
print "  printf-family 1st strings:     $stats{printf_first_string} / " . scalar(@printf_strings) . "\n";
print "\nInteger/char width requirements (based on all occurrences):\n";
print "  1-byte:  $stats{width_1byte}\n";
print "  2-byte:  $stats{width_2byte}\n";
print "  4-byte:  $stats{width_4byte}\n";
print "  8-byte:  $stats{width_8byte}\n";
print "  other:   $stats{width_other}\n";

print "\nDone.\n";
