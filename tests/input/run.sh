#!/bin/bash
# Types KEYS through a real fcitx5 in a private headless session (needs sway, fcitx5, grim).
# Build the keyboard first, in this folder: wayland-scanner client-header vk.xml vk.h; wayland-scanner private-code vk.xml vk.c;
#   gcc keys.c vk.c -o keys $(pkg-config --cflags --libs wayland-client xkbcommon)
# usage: run.sh BINARY PLATFORM IM_MODULE LAYOUT KEYS [VIM]   prints the saved file
B=$1 P=$2 IM=$3 LAYOUT=$4 KEYS=$5 VIM=${6:-false}
T=$(mktemp -d); mkdir -p $T/run $T/cfg/fcitx5 $T/cfg/Katib/katib $T/p; chmod 700 $T/run
printf '[Groups/0]\nName=D\nDefault Layout=us\nDefaultIM=%s\n[Groups/0/Items/0]\nName=%s\nLayout=\n[GroupOrder]\n0=D\n' $LAYOUT $LAYOUT > $T/cfg/fcitx5/profile
: > $T/p/a.md
cat > $T/sway <<S
output HEADLESS-1 resolution 1000x700
xwayland enable
default_border none
exec $T/inner.sh
S
cat > $T/inner.sh <<S
#!/bin/bash
unset QT_IM_MODULES QT_IM_MODULE GTK_IM_MODULE XMODIFIERS
[ "$IM" = none ] || export QT_IM_MODULE=$IM
QT_QPA_PLATFORM=offscreen fcitx5 --disable notificationitem >$T/fcitx.log 2>&1 &
sleep 2
QT_LOGGING_RULES="${LOG:-}" QT_QPA_PLATFORM=$P $B $T/p/a.md >$T/app.log 2>&1 &
sleep 3
fcitx5-remote -n > $T/im
$(realpath $(dirname $0))/keys ${XKB:-us} ${DELAY:-60} "\$KEYS"
sleep .9
grim $T/shot.png
swaymsg kill; sleep .7
swaymsg exit
S
sed -i "2i KEYS='$KEYS'" $T/inner.sh; chmod +x $T/inner.sh
env -u WAYLAND_DISPLAY -u DISPLAY -u SWAYSOCK -u HYPRLAND_INSTANCE_SIGNATURE -u DBUS_SESSION_BUS_ADDRESS XDG_RUNTIME_DIR=$T/run XDG_CONFIG_HOME=$T/cfg WLR_BACKENDS=headless WLR_RENDERER=pixman WLR_LIBINPUT_NO_DEVICES=1 timeout 25 dbus-run-session -- sway -c $T/sway >$T/sway.log 2>&1
echo "$P IM=$IM $LAYOUT xkb=${XKB:-us} keys=[$KEYS] vim=$VIM -> [$(cat $T/p/a.md)]  (fcitx: $(cat $T/im 2>/dev/null)) $T"
