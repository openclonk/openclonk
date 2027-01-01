#!/bin/bash

set -e

C4GROUP=$1
SRC_GROUP=$2
RESOURCES=${3:-$TARGET_BUILD_DIR/$UNLOCALIZED_RESOURCES_FOLDER_PATH}
TARGET_GROUP="$RESOURCES/$(basename "$SRC_GROUP")"

should_update() {
	[ -L "$TARGET_GROUP" ] && return 0
	[ ! -s "$TARGET_GROUP" ] && return 0
	[ -n "$(find "$SRC_GROUP" -newer "$TARGET_GROUP" -print -quit)" ]
}

mkdir -p "$RESOURCES"
if [ "$CONFIGURATION" = "Debug" ]; then
	echo "Linking $TARGET_GROUP..."
	rm -f "$TARGET_GROUP"
	ln -s "$SRC_GROUP" "$TARGET_GROUP"
elif should_update; then
	echo "Packing $TARGET_GROUP..."
	rm -f "$TARGET_GROUP"
	cd "$RESOURCES"
	"$C4GROUP" "$SRC_GROUP" -tz "$TARGET_GROUP"
	# Older c4group versions can report success after a packing failure.
	if [ ! -s "$TARGET_GROUP" ]; then
		echo "Failed to pack $TARGET_GROUP" >&2
		exit 1
	fi
else
	echo "No changes found for $TARGET_GROUP, skipping"
fi
