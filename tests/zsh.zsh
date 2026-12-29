source integrations/keyflip.zsh
_keyflip_bin=${commands[keyflip]}
BUFFER='echo Ghbdtn  x'
CURSOR=13 MARK=0 REGION_ACTIVE=0
LBUFFER=${BUFFER[1,CURSOR]}
_keyflip_apply word keep select
[[ $BUFFER == 'echo Привет  x' && $CURSOR == 13 ]] || exit 1
BUFFER='echo Ghbdtn vbh'
MARK=5 CURSOR=15 REGION_ACTIVE=1
_keyflip_apply selection keep select
[[ $BUFFER == 'echo Привет мир' && $CURSOR == 15 && $MARK == 5 && $REGION_ACTIVE == 1 ]] || exit 1
_keyflip_apply case keep collapse
[[ $BUFFER == 'echo Привет Мир' && $REGION_ACTIVE == 0 ]] || exit 1
print 'ZLE OK'
BUFFER='echo HE.ю  tail'
CURSOR=11 MARK=0 REGION_ACTIVE=0
for n in {1..10}; do
    LBUFFER=${BUFFER[1,CURSOR]}
    _keyflip_apply word keep select us || exit 1
    _keyflip_check_repeat
    expected='echo HE.ю  tail'
    if (( n % 2 )); then expected='echo РУю.  tail'; fi
    [[ $BUFFER == "$expected" && $CURSOR == 11 ]] || exit 1
done
CURSOR=10
_keyflip_check_repeat
[[ -z ${_keyflip_previous:-} ]] || exit 1
BUFFER='echo Ghbdtn'
CURSOR=11 LBUFFER=$BUFFER
_keyflip_apply word keep select us || exit 1
BUFFER='echo ghbdtn'
_keyflip_check_repeat
[[ -z ${_keyflip_previous:-} ]] || exit 1
print 'ZLE repeat OK'
BUFFER='echo Ghbdtn vbh'
MARK=5 CURSOR=15 REGION_ACTIVE=1
_keyflip_apply selection keep collapse us undo || exit 1
[[ $BUFFER == 'echo Привет мир' && $REGION_ACTIVE == 0 ]] || exit 1
_keyflip_apply selection keep collapse ru undo || exit 1
[[ $BUFFER == 'echo Ghbdtn vbh' ]] || exit 1
BUFFER='echo Щука'
MARK=5 CURSOR=9 REGION_ACTIVE=1
_keyflip_apply translit keep collapse us undo || exit 1
[[ $BUFFER == 'echo Shchuka' && $CURSOR == 12 ]] || exit 1
_keyflip_apply translit keep collapse us undo || exit 1
[[ $BUFFER == 'echo Щука' && $CURSOR == 9 ]] || exit 1
print 'ZLE selection undo and transliteration OK'

# Exercise both --switch and the repeat's --layout without touching the desktop.
export XDG_SESSION_TYPE=wayland DBUS_SESSION_BUS_ADDRESS=unix:path=/dev/null
zle() {
    if [[ $1 == -M ]]; then message=$2; fi
}
BUFFER='echo HE.ю  tail'
CURSOR=11 MARK=0 REGION_ACTIVE=0
for expected in 'echo РУю.  tail' 'echo HE.ю  tail'; do
    LBUFFER=${BUFFER[1,CURSOR]}
    message=''
    _keyflip_receive 0 <<< 'word switch select us'
    [[ $BUFFER == "$expected" && $CURSOR == 11 && $message == *'не удалось сменить раскладку'* ]] || exit 1
    _keyflip_check_repeat
done
BUFFER=$'echo Ghbdtn\n\n'
MARK=5 CURSOR=${#BUFFER} REGION_ACTIVE=1
for expected in $'echo Привет\n\n' $'echo Ghbdtn\n\n'; do
    message=''
    _keyflip_receive 0 <<< 'selection switch collapse us undo'
    [[ $BUFFER == "$expected" && $CURSOR == ${#expected} && $MARK == 5 && $REGION_ACTIVE == 0 ]] || exit 1
    [[ $message == *'не удалось сменить раскладку'* ]] || exit 1
    _keyflip_check_repeat
done
# The filter rejects NUL even when switching was requested.
BUFFER=$'echo Ghbdtn\0'
MARK=5 CURSOR=${#BUFFER} REGION_ACTIVE=1
_keyflip_apply selection switch collapse us undo && exit 1
[[ $? == 1 && $BUFFER == $'echo Ghbdtn\0' && $REGION_ACTIVE == 1 ]] || exit 1
print 'ZLE layout and filter errors OK'
