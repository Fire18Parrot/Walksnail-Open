#!/bin/sh
# wssh.sh -- ssh to the goggles over their Wi-Fi STA address.
#   wssh.sh 'command'            run a command
#   wssh.sh 'cat > /path' < file upload via stdin
IP=${GOGGLES_IP:?set GOGGLES_IP to the goggles Wi-Fi address}
SSH_ASKPASS=${SSH_ASKPASS:?set SSH_ASKPASS to a script that prints the root password} SSH_ASKPASS_REQUIRE=force \
setsid -w ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o ConnectTimeout=8 -o LogLevel=ERROR \
 -o KexAlgorithms=diffie-hellman-group14-sha256 -o Ciphers=aes128-ctr -o MACs=hmac-sha2-256 \
 -o HostKeyAlgorithms=ssh-rsa -o PubkeyAcceptedAlgorithms=ssh-rsa -o PreferredAuthentications=password -o PubkeyAuthentication=no \
 root@"$IP" "$@"
