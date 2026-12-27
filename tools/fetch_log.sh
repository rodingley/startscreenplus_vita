#!/bin/sh
# make log: the plugin's log, and the screenshots taken since the last time,
# from the Vita over VitaShell's FTP (press SELECT in VitaShell first). Each
# screenshot is deleted from the Vita once it is safely in build/screenshots.
# usage: fetch_log.sh <Vita IP> <build folder>
ip="$1"
out="$2"
base="ftp://$ip:1337"

curl --fail -sS -o "$out/StartScreenPlus_log.txt" "$base/ur0:/tai/StartScreenPlus_log.txt" || {
    echo "Couldn't reach the Vita at $ip: is VitaShell's FTP on (SELECT)?"
    exit 1
}
echo "Log: build/StartScreenPlus_log.txt"
# The start before this one (the log is rotated at each start), so a test
# over two restarts reads both.
if curl --fail -sS -o "$out/StartScreenPlus_log_prev.txt" "$base/ur0:/tai/StartScreenPlus_log_prev.txt" 2>/dev/null; then
    echo "Previous start's log: build/StartScreenPlus_log_prev.txt"
fi
# What is in ur0:tai and ux0:music, so test files nobody needs can be found.
{
    echo "ur0:tai"
    curl -sS "$base/ur0:/tai/"
    echo "ux0:music"
    curl -sS "$base/ux0:/music/"
    echo "ur0:tai/config.txt"
    curl -sS "$base/ur0:/tai/config.txt"
} | tr -d '\r' > "$out/vita_files.txt"

# Screenshots are ux0:picture/SCREENSHOT/<folder>/<name>. One is new if it
# wasn't on the Vita at the last make log (build/screenshots/.seen), so one
# taken with the Vita's date set back counts too (the clock tests), and a name
# with spaces is read whole. Before there is a .seen: those named by date
# (<date>-<time>.<ext>) after .last; the first time ever, the last 3 hours'.
shots="$out/screenshots"
mkdir -p "$shots"
last=$(cat "$shots/.last" 2>/dev/null || date -v-3H +%Y-%m-%d-%H%M%S)
case "$last" in  # an older make log could leave a game's name here
    [0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9]) ;;
    *) last=$(date -v-3H +%Y-%m-%d-%H%M%S) ;;
esac
seen="$shots/.seen"
listing="$shots/.listing"
fails="$shots/.failed"
pngs="$shots/.new"
newest="$last"
count=0
: > "$listing"
: > "$fails"
: > "$pngs"
# The names in an FTP listing, whole: what follows its first 8 fields.
# want: d for folders, - for files.
names() {
    curl --fail -sS "$1" | tr -d '\r' | awk -v want="$2" 'substr($1, 1, 1) == want {
        s = $0; for (i = 1; i <= 8; i++) sub(/^[^ ]+ +/, "", s); print s }'
}
url() { printf '%s' "$1" | sed 's/ /%20/g'; }
names "$base/ux0:/picture/SCREENSHOT/" d > "$shots/.dirs"
while IFS= read -r dir; do
    names "$base/ux0:/picture/SCREENSHOT/$(url "$dir")/" - | while IFS= read -r file; do echo "$dir/$file"; done
done < "$shots/.dirs" >> "$listing"
rm -f "$shots/.dirs"
while IFS= read -r path; do
    file="${path##*/}"
    stamp="${file%.*}"
    if [ -f "$seen" ]; then
        grep -qxF "$path" "$seen" && continue
    else
        case "$stamp" in
            [0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9]) ;;
            *) continue ;;
        esac
        expr "$stamp" \> "$last" > /dev/null || continue
    fi
    if curl --fail -sS -o "$shots/$file" "$base/ux0:/picture/SCREENSHOT/$(url "$path")" && [ -s "$shots/$file" ]; then
        count=$((count + 1))
        case "$file" in *.png) echo "$shots/$file" >> "$pngs" ;; esac
        curl --fail -sS -o /dev/null -Q "DELE /ux0:/picture/SCREENSHOT/$path" "$base/" ||
            echo "Couldn't delete $file from the Vita"
        # Only a date-named screenshot moves .last on (a game-named one,
        # "Infinity Blade_3", sorted after every date and stopped it).
        case "$stamp" in
            [0-9][0-9][0-9][0-9]-[0-9][0-9]-[0-9][0-9]-[0-9][0-9][0-9][0-9][0-9][0-9])
                if expr "$stamp" \> "$newest" > /dev/null; then newest="$stamp"; fi ;;
        esac
    else
        rm -f "$shots/$file"
        echo "$path" >> "$fails"
    fi
done < "$listing"
if [ -s "$fails" ]; then
    echo "Couldn't bring back (still on the Vita; make log tries again):"
    sed 's/^/  /' "$fails"
fi
# What was there this time, but for the ones that failed, which stay new.
grep -vxF -f "$fails" "$listing" > "$seen"
rm -f "$listing" "$fails"
echo "$newest" > "$shots/.last"

# Files on the Vita to delete, one path a line (ux0:..., ur0:...), listed in
# build/vita_delete.txt: deleted, then the list is emptied.
if [ -s "$out/vita_delete.txt" ]; then
    while IFS= read -r path; do
        [ -n "$path" ] || continue
        dev="${path%%:*}"
        rest="${path#*:}"
        if curl --fail -sS -o /dev/null -Q "DELE /$dev:/${rest#/}" "$base/"; then
            echo "Deleted $path from the Vita"
        else
            echo "Couldn't delete $path"
        fi
    done < "$out/vita_delete.txt"
    : > "$out/vita_delete.txt"
fi
echo "$count new screenshot(s) in build/screenshots (deleted from the Vita)"

# The panel's centring, measured on each new screenshot that shows it.
off=0
while IFS= read -r png; do
    python3 "$(dirname "$0")/check_centring.py" "$png" || off=1
done < "$pngs"
rm -f "$pngs"
[ "$off" = 0 ] || echo "A screenshot shows the panel off centre: see above."
