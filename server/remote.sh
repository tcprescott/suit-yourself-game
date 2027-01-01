#!/bin/bash
# The part of deploy.sh that runs on the server, in ~/suit-yourself: remote.sh NAME yes|no (is it our own server?)
set -euo pipefail
main() {  # Read whole before it runs, because it replaces its own file.
name=$1 ours=$2
cd ~/suit-yourself
root=(env); [ "$(id -u)" = 0 ] || root=(sudo -n)

if ! type -P docker >/dev/null; then
    echo "Installing Docker."
    "${root[@]}" apt-get update -q
    "${root[@]}" env DEBIAN_FRONTEND=noninteractive apt-get install -yq docker.io docker-compose-v2 docker-buildx
fi
"${root[@]}" docker compose version >/dev/null 2>&1 || { echo "Docker is here, but not its \"compose\" command. Install that first."; exit 1; }

# Written over the old files, so that the folders which the containers see stay the same ones.
rm -rf libs relay
cp -r new/. . && rm -rf new
[ "$ours" = no ] || cp relay/public/privacy.html relay/public/privacy.css server/pages/
cd server
docker() { "${root[@]}" docker "$@"; }  # The program, not this function again.

files=compose.yaml:compose.proxy.yaml:compose.internet.yaml
caddy=$(docker ps -q --filter label=com.docker.compose.project=suit-yourself --filter label=com.docker.compose.service=caddy)
if [ -z "$caddy" ] && [ -n "$(ss -ltnH '( sport = :80 or sport = :443 )')" ]; then
    files=compose.yaml:compose.proxy.yaml
fi
printf 'DOMAIN=%s\nCOMPOSE_FILE=%s\n' "$name" "$files" >.env  # "docker compose" reads it in this folder.

echo "Building the server."
docker compose build -q --pull
[[ $files != *internet* ]] || docker compose pull -q caddy
echo "Starting it. If matches are being played, this waits for them, up to an hour. You can close this window meanwhile."
# In a session of its own, because a lost connection in the middle would leave the old one stopped and the new one not started.
setsid nohup "${root[@]}" docker compose up -d --remove-orphans >update.log 2>&1 </dev/null &
wait $! || { cat update.log; exit 1; }

if [[ $files == *internet* ]]; then
    echo "Waiting for the certificate."
    for _ in $(seq 60); do
        curl -fsS -o /dev/null --max-time 5 "https://$name/" 2>curl.log && { rm curl.log; return; }
        sleep 2
    done
    echo "https://$name doesn't answer yet: $(cat curl.log)"
    echo "Does the name point to this computer, and are TCP ports 80 and 443 open? Caddy says:"
    docker compose logs --tail 5 caddy
    exit 1
fi
cat <<END

Another web server already uses port 80 or 443 here, so the last step is yours: let it pass $name
on to 127.0.0.1:24517, with encryption. It must log neither requests nor failed ones, which have players' addresses,
names and room codes in them. For Caddy, that is this in its Caddyfile, and the "log default" part of
~/suit-yourself/server/caddy/Caddyfile at its top:

    $name {
        reverse_proxy 127.0.0.1:24517
    }

For nginx, once certbot has made a certificate for $name, put this into its "server" block:

    location / {
        proxy_pass http://127.0.0.1:24517;
        proxy_http_version 1.1;
        proxy_set_header Upgrade \$http_upgrade;
        proxy_set_header Connection "upgrade";
        proxy_set_header Host \$host;
        proxy_set_header X-Forwarded-For \$remote_addr;
        proxy_read_timeout 1h;
        access_log off;
        error_log /dev/null;
    }
END
}
main "$@"
