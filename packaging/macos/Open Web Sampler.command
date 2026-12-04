#!/bin/bash
# Clears the download quarantine flag macOS puts on apps that are not notarized, then opens Web Sampler.

here="$(cd "$(dirname "$0")" && pwd)"

for app in "/Applications/Web Sampler.app" "$HOME/Applications/Web Sampler.app" "$here/Web Sampler.app"; do
    if [ -d "$app" ]; then
        echo "Clearing the quarantine flag on: $app"
        xattr -dr com.apple.quarantine "$app" 2>/dev/null
        open "$app"
        exit 0
    fi
done

echo "Web Sampler.app was not found in Applications or next to this file."
echo "Drag it into Applications, then run this again."
read -n 1 -s -r -p "Press any key to close."
echo
exit 1
