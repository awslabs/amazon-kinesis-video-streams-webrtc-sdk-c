#!/bin/bash
#
# Deletes KVS signaling channels by name.
#
# Usage: ./delete-channel.sh <channel-name>...

set -uo pipefail

if [ $# -eq 0 ]; then
    echo "Usage: $0 <channel-name>..."
    exit 1
fi

ERROR_FILE="$(mktemp)"
trap 'rm -f "$ERROR_FILE"' EXIT

# The last AWS CLI error, on one line
error_text() {
    tr -s '\n' ' ' < "$ERROR_FILE" | sed -e 's/^ *//' -e 's/ *$//'
}

for CHANNEL_NAME in "$@"; do
    if ! CHANNEL_ARN="$(aws kinesisvideo describe-signaling-channel --channel-name "$CHANNEL_NAME" \
        --query ChannelInfo.ChannelARN --output text 2> "$ERROR_FILE")"; then
        if grep -q ResourceNotFoundException "$ERROR_FILE"; then
            echo "Channel $CHANNEL_NAME does not exist. Nothing to delete."
        else
            echo "::warning::Could not look up signaling channel $CHANNEL_NAME, so it was not deleted: $(error_text)"
        fi
        continue
    fi

    # TODO: This doesn't handle a channel linked to a stream for media storage (JoinStorageSession).
    if aws kinesisvideo delete-signaling-channel --channel-arn "$CHANNEL_ARN" 2> "$ERROR_FILE"; then
        echo "Deleted channel $CHANNEL_NAME"
    else
        echo "::warning::Could not delete signaling channel $CHANNEL_NAME: $(error_text)"
    fi
done

exit 0
