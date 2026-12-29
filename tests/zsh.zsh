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
