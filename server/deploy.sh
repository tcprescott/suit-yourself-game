#!/bin/bash
# Put the server on a computer on the internet, or update it there:
#   server/deploy.sh root@ADDRESS NAME
# ADDRESS is that computer's, for ssh, and NAME the one that players type, which has to point to it already.
# It sends this folder's committed files, so the other computer needs no access to the repository. An update waits up
# to an hour for matches that are being played. The guide is recomp/docs/own-server.md.
set -euo pipefail
[ $# = 2 ] || { sed -n '2,6s/^# \{0,1\}//p' "$0"; exit 2; }
host=$1 name=$2
[[ $name =~ ^[A-Za-z0-9.-]+$ ]] || { echo "$name is not a name such as play.example.com."; exit 2; }
cd "$(dirname "$0")/.."

# Our own server shows our privacy policy. It is not for servers that others run.
ours=$(sed -n 's/^const OURS = "\(.*\)";$/\1/p' relay/public/app.js)
[ "$name" = "$ours" ] && ours=yes || ours=no

echo "Sending the files to $host."
git archive --format=tar HEAD server libs/netplay relay/public LICENSE |
    ssh "$host" 'rm -rf suit-yourself/new && mkdir -p suit-yourself/new && tar -x -C suit-yourself/new'
ssh "$host" bash suit-yourself/new/server/remote.sh "$name" "$ours"
echo "Done: https://$name"
