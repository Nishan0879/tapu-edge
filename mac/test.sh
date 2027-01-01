#!/bin/bash
# Runs on a real Mac (GitHub Actions). Writes test-results/<name>*.
N=$1; R=test-results; mkdir -p $R; O="$R/$N.txt"; : > "$O"; say() { echo "$*" | tee -a "$O"; }
ok() { if [ "$1" = 0 ]; then say "PASS  $2"; else say "FAIL  $2"; fi; }
say "$(sw_vers -productVersion) $(uname -m)"
clang++ -std=c++17 -O2 -o /tmp/gt test.cpp && /tmp/gt > /tmp/gt.txt; ok $? "finger logic: $(tail -1 /tmp/gt.txt)"
mkdir -p /tmp/app; ditto -x -k release/Tapu-Edge-Mac.zip /tmp/app; A="/tmp/app/Tapu Edge.app"; B="$A/Contents/MacOS/TapuEdge"
codesign --verify --strict "$A"; ok $? "signature is valid"; lipo -archs "$B" | grep -q "x86_64 arm64"; ok $? "both chips: $(lipo -archs "$B")"
clang++ -std=c++17 -o /tmp/keytest mac/keytest.mm -framework Cocoa
# the permission that a user gives in System Settings
give() { sudo sqlite3 "/Library/Application Support/com.apple.TCC/TCC.db" "INSERT OR REPLACE INTO access (service,client,client_type,auth_value,auth_reason,auth_version,indirect_object_identifier,flags) VALUES ('$1','$2',$3,2,4,1,'UNUSED',0);" 2>&1 | tee -a "$O"; }
"$B" --details >> "$O"
give kTCCServiceAccessibility np.tapu.edge 0; give kTCCServiceAccessibility /tmp/keytest 1; give kTCCServicePostEvent /tmp/keytest 1; give kTCCServiceListenEvent /tmp/keytest 1; sudo killall tccd 2>/dev/null; sleep 2
open "$A" --args --show; sleep 5; pgrep -x TapuEdge >/dev/null; ok $? "the app starts"; screencapture -x $R/$N-window.png
/tmp/keytest $("$B" --details | sed -n 's/Trigger key: //p') > /tmp/keys.txt; K=$?; [ $K = 2 ] && say "NOT POSSIBLE HERE  the key test: no permission" || ok $K "the \` key: other programs received $(cat /tmp/keys.txt), expected a\`\`bc"
killall TapuEdge; sleep 1
for e in right left top bottom mute; do "$B" --hidden --demo $e 2>> /tmp/err.txt & sleep 2.2; screencapture -x $R/$N-$e.png; kill %% ; wait 2>/dev/null; done; say "demo slides drawn"
# the Tapu island
python3 - <<'P' &
import socket,os
p='/tmp/edge.sock'
if os.path.exists(p): os.unlink(p)
s=socket.socket(socket.AF_UNIX); s.bind(p); s.listen(); s.settimeout(40); f=open('/tmp/sock.txt','w')
import threading
def one(c):
    while True:
        d=c.recv(4096)
        if not d: return
        f.write(d.decode()); f.flush(); c.send(b'1')
try:
    while True: threading.Thread(target=one,args=(s.accept()[0],),daemon=True).start()
except Exception: pass
P
sleep 1; defaults write np.tapu.edge Island -int 1; TAPU_TEST_PIPE=/tmp/edge.sock "$B" --hidden & sleep 3; kill %%; grep -q hello /tmp/sock.txt; ok $? "it finds the island"
TAPU_TEST_PIPE=/tmp/edge.sock "$B" --hidden --demo tapu & sleep 3; kill %%; grep -q '"open"' /tmp/sock.txt; ok $? "a double-tap in the left corner opens Tapu"
"$B" --details >> "$O"; cat /tmp/err.txt 2>/dev/null | head -5 >> "$O"; exit 0
