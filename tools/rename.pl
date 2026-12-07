#!/usr/bin/env perl
# Rebrands upstream end4pC text as bloom-shell. Used as a filter (reads stdin, writes stdout) by tools/sync-upstream.sh,
# and in place with `tools/rename.pl FILE...`. Must stay idempotent: its output contains no "end4pC".
#
#   bloom-shell  the product name in human text (docs, UI strings, notifications) and the user config dir ~/.config/bloom-shell
#   bloom        everything under the hood: binaries, CLI, sockets, D-Bus, namespaces, env vars, state/cache dirs
use strict;
use warnings;

our $SUBCOMMANDS = join '|', qw(
    accentpick aipanel applytheme audiomenu autostart batterypanel brightness calculat3 clockpanel collage config conflicts control
    desktopmenu dnd dock drives fil3s forcequit game help identify imag3s keybinds launcher lock magnifier media music notifs osk
    overview panel part3d ping play3r power quit recording reminder respanel restart rules run screenshot selector session set
    settings shapes softwar3 stopwatch switcher system t3xt tasks timer tools tray tzsync update updates vid3os videosync view3r
    visualizer volume weatherpanel widgets window workspace);

if (@ARGV) {  # in place: tools/rename.pl FILE...
    for my $file (@ARGV) {
        open my $in, '<:raw', $file or die "$file: $!";
        my @lines = <$in>;
        close $in;
        my @out = map { rebrand($_) } @lines;
        next if join('', @out) eq join('', @lines);
        open my $o, '>:raw', $file or die "$file: $!";
        print $o @out;
        close $o;
    }
} else {      # filter: stdin -> stdout
    binmode STDIN, ':raw';
    binmode STDOUT, ':raw';
    print rebrand($_) while <STDIN>;
}

sub rebrand {
    local $_ = shift;
    return $_ unless /end4pc/i;
    # kept as is: links to upstream and the family name baked into the bundled icon font
    s{pctrade/end4pC}{\x01GH\x01}g;
    s{End4pC Material Symbols}{\x01FONT\x01}g;
    # paths
    s{\.local/share/end4pC(?![-\w])}{.config/bloom-shell}g;    # the user's config folder
    s{\.config/end4pC(?![-\w])}{Projects/bloom-shell}g;        # the project folder (upstream required ~/.config/end4pC)
    # identifiers in other casings
    s{END4PC}{BLOOM}g;
    s{End4pC}{BloomShell}g;
    s{end4pc}{bloom}g;
    # the binary looked up by process name, or run as a command
    s{\b(pkill|pgrep|pidof|killall)((?:\s+-\w+)*)\s+end4pC(?![-.\w])}{$1$2 bloom}g;
    s{(?<![-/\w.])end4pC(?=\s+['"]?(?:$SUBCOMMANDS)\b)}{bloom}go;
    s{(?<![-/\w.])end4pC(?=\s+--?\w)}{bloom}g;
    # the name in prose: after a space, bracket or emphasis, not glued to a path, file name or identifier
    s{(?<![^\s(\[>*])end4pC(?![-_/\w])(?!\.\w)}{bloom-shell}g;
    # everything else is under the hood
    s{end4pC}{bloom}g;
    s{\x01GH\x01}{pctrade/end4pC}g;
    s{\x01FONT\x01}{End4pC Material Symbols}g;
    return $_;
}
