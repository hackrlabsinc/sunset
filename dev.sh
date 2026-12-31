# Opens Sunset from this checkout, and reopens it after each save that builds.
# Arguments go to Sunset. Ctrl+C stops it.

program=.blood/dev/sunset
app=
mkdir -p "$(dirname "$program")"

close_app() {
	if [ -n "$app" ]; then
		kill "$app" 2>/dev/null || true
		wait "$app" 2>/dev/null || true
		app=
	fi
}

# A failed build prints its errors and leaves the last good window open. So does a build that
# changes nothing, such as after an edit to a test. Painting is too slow without
# optimizations, so this is a release build.
rebuild() {
	if blood build sunset.main -o "$program.next"; then
		if [ -n "$app" ] && kill -0 "$app" 2>/dev/null && cmp -s "$program.next" "$program"; then
			return
		fi
		close_app
		mv "$program.next" "$program"
		"$program" "$@" &
		app=$!
	fi
}

# Start watching before the first build, so edits made during it count.
exec 3< <(
	exec fswatch --recursive --one-per-batch --latency 0.2 --extended \
		--event Created --event Updated --event Removed --event Renamed --event MovedTo \
		--exclude '.*' --include '\.(blood|c|h)$' shape graphics paint lettering document files app
)
watcher=$!

trap 'close_app; kill "$watcher" 2>/dev/null || true' EXIT
trap 'exit 0' INT TERM

rebuild "$@"
while read -r _ <&3; do
	# Saves that arrive during a build queue up here. Wait for a pause, then build once for them all.
	while read -r -t 0.3 _ <&3; do :; done
	rebuild "$@"
done
