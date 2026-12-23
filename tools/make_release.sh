#!/bin/sh
# Release of the Amiga version for GitHub and WARP HUB.
# Number: HORDE_VERSION in src/core/version.h (= $VER of build/amiga/Horde and HordeLaunch).
#   releases/amiga/Horde.info          drawer icon (WARP logo)
#   releases/amiga/Horde/              the drawer without the game's files (in git):
#       Horde, Horde.info                 the launcher (settings window), its icon (no Tool Types)
#       HordeGame                         the game (build/amiga/Horde), started by the launcher
#       WarpReport                        the shared report program of the ports (F10), no icon:
#                                         AmigaGAMES/MegaDrive_common/WarpReport/build/WarpReport
#       doc/, doc.info                    PL/EN descriptions, release history PL/EN/DE, Install.txt
#       data/ReadMe.txt, music/ReadMe.txt what to put there
#   releases/amiga/Horde-<v>.zip       the same as a ZIP (in git)
#   private/Horde-<v>-full.zip         the same + the CD files (data/) and the converted
#                                      music (music/): only for the private RP4 source
# Older ZIPs -> private/old/. The public tree never gets a file of the game.
#   sh tools/make_release.sh
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/^#define HORDE_VERSION *"\(.*\)"/\1/p' src/core/version.h)
[ -n "$V" ] || { echo "HORDE_VERSION not found in src/core/version.h" >&2; exit 1; }
G=Horde
R=releases/amiga
D=docs/release/amiga
B=build/amiga/$G
L=build/amiga/HordeLaunch
WR=${WARPREPORT:-../MegaDrive_common/WarpReport/build/WarpReport}
CD=extracted/cd
MUS=build/music
PY=${PYTHON:-python}

has() { $PY -c "import sys; sys.exit(0 if sys.argv[2].encode('latin-1') in open(sys.argv[1], 'rb').read() else 1)" "$@"; }
for f in "$B" "$L"; do
	has "$f" "\$VER: $G $V (" || { echo "$f is not $V: sh docker/build_amiga.sh first" >&2; exit 1; }
done

rm -rf "$R/$G"
mkdir -p "$R/$G/doc" "$R/$G/data" "$R/$G/music"
cp "$L" "$R/$G/$G"
cp "$B" "$R/$G/${G}Game"
[ -f "$WR" ] || { echo "$WR missing (the shared WarpReport, sh build.sh there)" >&2; exit 1; }
cp "$WR" "$R/$G/WarpReport"
$PY tools/make_icon.py "$R/$G/$G.info" --frame tools/release/icon/horde_icon.png --crop 0 0 96 60 >/dev/null
for f in Install.txt $G.txt ${G}_en.txt ${G}_release.txt ${G}_release_en.txt ${G}_release_de.txt; do
	$PY tools/ascii_text.py "$D/$f" "$R/$G/doc/$f"
done
$PY tools/ascii_text.py "$D/data_ReadMe.txt" "$R/$G/data/ReadMe.txt"
$PY tools/ascii_text.py "$D/music_ReadMe.txt" "$R/$G/music/ReadMe.txt"
cp tools/release/icon/warp-drawer.info "$R/$G.info"
$PY -W ignore::DeprecationWarning tools/make_doc_icon.py "$R/$G/doc.info" --frame tools/release/icon/drawer.png --crop 0 0 46 40 --transparent --drawer --window 430 230 --pos 130 12 >/dev/null
# texts with icons (MultiView); a name with .info at most 30 characters (FFS)
for t in Install.txt:doc_i:72:10 $G.txt:doc_pl:72:80 ${G}_en.txt:doc_en:282:80 ${G}_release.txt:doc_pl:72:150 ${G}_release_en.txt:doc_en:282:150 ${G}_release_de.txt:doc_i:177:150; do
	IFS=: read -r f pic x y <<EOT
$t
EOT
	[ $(printf '%s.info' "$f" | wc -c) -le 30 ] || { echo "$f.info: name longer than 30 characters" >&2; exit 1; }
	$PY -W ignore::DeprecationWarning tools/make_doc_icon.py "$R/$G/doc/$f.info" --frame "tools/release/icon/$pic.png" --crop 0 0 36 44 --transparent --project SYS:Utilities/MultiView --pos "$x" "$y" >/dev/null
done

# nothing of the game in the public tree
if find "$R/$G" -type f | grep -iE '\.(vdo|vdx|pkg|exe|raw|wav)$'; then
	echo "game files in $R/$G" >&2
	exit 1
fi

mkdir -p private/old
for f in "$R"/$G-*.zip private/$G-*-full.zip; do
	[ -e "$f" ] || continue
	case "$f" in "$R/$G-$V.zip"|"private/$G-$V-full.zip") ;; *) git rm -q --cached "$f" 2>/dev/null || true; mv "$f" private/old/ ;; esac
done
rm -f "$R/$G-$V.zip"
$PY tools/make_zip.py "$R/$G-$V.zip" "$R" $G

# the full package: the CD files and the music (checked against the list)
ADD="--add $CD/HORDE.EXE $G/data/HORDE.EXE --add $CD/HORDE.PKG $G/data/HORDE.PKG"
n=0
for f in "$CD"/*.VDO "$CD"/*.VDX; do
	ADD="$ADD --add $f $G/data/$(basename "$f")"
	n=$((n + 1))
done
[ $n -eq 31 ] || { echo "$CD: $n videos, 31 expected" >&2; exit 1; }
for t in 02 03 04 05 06 07 08 09 10 11 12 13; do
	[ -f "$MUS/track$t.raw" ] || { echo "$MUS/track$t.raw missing (tools/make_music.py)" >&2; exit 1; }
	ADD="$ADD --add $MUS/track$t.raw $G/music/track$t.raw"
done
rm -f "private/$G-$V-full.zip"
$PY tools/make_zip.py "private/$G-$V-full.zip" "$R" $G $ADD
ls -l "$R/$G-$V.zip" "private/$G-$V-full.zip"
