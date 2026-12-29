# Source from interactive zsh. Only the current ZLE buffer is editable.
[[ -o interactive ]] || return 0
# Resolve the companion binary once, including a local build outside PATH.
typeset -g _keyflip_bin=${${(%):-%x}:A:h}/../build/keyflip
if [[ ! -x $_keyflip_bin ]]; then
    _keyflip_bin=${${(%):-%x}:A:h}/../../bin/keyflip
fi
if [[ ! -x $_keyflip_bin ]]; then
    _keyflip_bin=${commands[keyflip]:-}
fi
[[ -x $_keyflip_bin ]] || return 0
autoload -Uz add-zle-hook-widget

_keyflip_forget() {
    unset _keyflip_previous _keyflip_current _keyflip_start _keyflip_cursor _keyflip_target
    unset _keyflip_op _keyflip_time
}

_keyflip_check_repeat() {
    [[ -n ${_keyflip_current:-} ]] || return 0
    if (( CURSOR != _keyflip_cursor || (REGION_ACTIVE && (_keyflip_start != MARK || ${#_keyflip_current} != CURSOR - MARK)) )) ||
        [[ ${BUFFER[_keyflip_start+1,_keyflip_start+${#_keyflip_current}]} != "$_keyflip_current" ]]; then
        _keyflip_forget
    fi
}

_keyflip_apply() {
    emulate -L zsh
    # Keep ZLE in the foreground while a helper switches the layout.
    unsetopt monitor
    setopt extendedglob
    local op=$1 flags=$2 keep=$3 part result stem target
    local -i begin end selected=0 rc=0
    local -a args
    local -i undo=0
    [[ $op == (selection|translit) && ${5:-} == undo ]] && undo=1
    if [[ $op != "${_keyflip_op:-}" || ( $op != word && $undo == 0 ) ]] || (( SECONDS - ${_keyflip_time:-0} > 60 )); then
        _keyflip_forget
    fi
    if (( REGION_ACTIVE == 1 && MARK != CURSOR )); then
        [[ $op == word ]] && return 0
        (( begin = MARK < CURSOR ? MARK : CURSOR ))
        (( end = MARK > CURSOR ? MARK : CURSOR ))
        selected=1
    elif [[ $op == (selection|translit) ]]; then
        (( undo && ${+_keyflip_current} && CURSOR == _keyflip_cursor )) || return 0
        begin=$_keyflip_start
        end=$CURSOR
        [[ ${BUFFER[begin+1,end]} == "$_keyflip_current" ]] || { _keyflip_forget; return 0; }
        selected=1
    else
        stem=${LBUFFER%%[[:blank:]]#}
        [[ -n $stem ]] || return 0
        part=${stem##*[[:space:]]}
        [[ -n $part ]] || return 0
        (( end = ${#stem}, begin = end - ${#part} ))
    fi
    part=${BUFFER[begin+1,end]}
    if [[ -n ${_keyflip_current:-} && $part == "$_keyflip_current" ]] &&
        (( begin == _keyflip_start && CURSOR == _keyflip_cursor )); then
        # A second conversion is ambiguous for mixed alphabets and punctuation.
        # Swap the exact pair while the same word is still under the caret.
        result=$_keyflip_previous
        [[ $_keyflip_target == us ]] && target=ru || target=us
        (( undo )) && target=$_keyflip_target
        if [[ $flags == switch && $op != translit ]]; then
            command "$_keyflip_bin" --layout "$target" || rc=$?
            (( rc == 0 || rc == 3 )) || return 1
        fi
    else
        _keyflip_forget
        [[ $flags == switch ]] && args+=(--switch)
        [[ ${4:-} == ru ]] && args+=(--ru)
        [[ $op == word ]] && args+=(--report-layout)
        # Preserve trailing line breaks and the filter's exit status.
        result=$(
            print -rn -- "$part" | command "$_keyflip_bin" --filter "$op" "${args[@]}"
            rc=$?
            print -rn .
            exit $rc
        ) || rc=$?
        # Status 3 means the text was written before the layout switch failed.
        [[ $rc == 0 || ( $rc == 3 && $flags == switch ) ]] || return 1
        result=${result%.}
        if [[ $op == word ]]; then
            target=${result[1,2]}
            [[ $target == us || $target == ru ]] || return 1
            result=${result[3,-1]}
        fi
    fi
    [[ -n $result && $result != "$part" ]] || return 0
    local -i position=$CURSOR
    BUFFER[begin+1,end]=$result
    if (( selected )); then
        MARK=$begin
        CURSOR=$((begin + ${#result}))
        [[ $keep == collapse ]] && REGION_ACTIVE=0 || REGION_ACTIVE=1
    else
        CURSOR=$((position + ${#result} - ${#part}))
    fi
    if [[ $op == word ]] || (( undo && ${#part} <= 4096 && ${#result} <= 4096 )); then
        (( undo )) && target=${4:-us}
        typeset -g _keyflip_op="$op"
        typeset -gi _keyflip_time=$SECONDS
        typeset -g _keyflip_previous="$part" _keyflip_current="$result" _keyflip_target="$target"
        typeset -gi _keyflip_start=$begin _keyflip_cursor=$CURSOR
    else
        _keyflip_forget
    fi
    return $rc
}

_keyflip_receive() {
    local op flags keep layout reverse
    read -r -u "$1" op flags keep layout reverse || return
    case $op in
        word|selection|case|invert|translit)
            _keyflip_apply "$op" "$flags" "$keep" "$layout" "$reverse" || {
                if (( $? == 3 )); then
                    zle -M "KeyFlip: текст изменён, но не удалось сменить раскладку. Проверьте US и RU."
                else
                    zle -M "KeyFlip: не удалось обработать текст."
                fi
            }
            ;;
    esac
    zle -R
}

_keyflip_attach() {
    [[ -n ${XDG_RUNTIME_DIR:-} && -z ${SSH_TTY:-} ]] || return 0
    local pipe=$XDG_RUNTIME_DIR/keyflip-zle-$$
    if [[ ${TERM_PROGRAM:-} == Freelens ]]; then
        pipe=$XDG_RUNTIME_DIR/keyflip-lens-$PPID-$$
    elif [[ -z ${KONSOLE_DBUS_SERVICE:-} && ${TERM_PROGRAM:-} != vscode ]]; then
        return 0
    fi
    [[ -z ${_keyflip_fd:-} ]] || return 0
    command mkfifo -m 600 -- "$pipe" || return 0
    typeset -g _keyflip_fd
    if exec {_keyflip_fd}<>"$pipe"; then
        typeset -g _keyflip_pipe="$pipe"
        zle -F -w "$_keyflip_fd" _keyflip_receive
    else
        command unlink -- "$pipe"
    fi
}

_keyflip_detach() {
    _keyflip_forget
    if [[ -n ${_keyflip_fd:-} ]]; then
        zle -F "$_keyflip_fd"
        exec {_keyflip_fd}>&-
        unset _keyflip_fd
        command unlink -- "$_keyflip_pipe"
        unset _keyflip_pipe
    fi
}

zle -N _keyflip_receive
add-zle-hook-widget line-pre-redraw _keyflip_check_repeat
if [[ ${TERM_PROGRAM:-} == Freelens && -z ${SSH_TTY:-} ]]; then
    # xterm.js sends focus reports for the terminal pane. A hidden tab
    # must not accept commands meant for the active search or editor.
    _keyflip_focus_start() { print -n $'\e[?1004h' }
    _keyflip_focus_end() {
        print -n $'\e[?1004l'
        _keyflip_detach
    }
    zle -N _keyflip_attach
    zle -N _keyflip_detach
    for _keyflip_map in emacs viins vicmd; do
        bindkey -M "$_keyflip_map" '^[[I' _keyflip_attach
        bindkey -M "$_keyflip_map" '^[[O' _keyflip_detach
    done
    unset _keyflip_map
    add-zle-hook-widget line-init _keyflip_focus_start
    add-zle-hook-widget line-finish _keyflip_focus_end
else
    add-zle-hook-widget line-init _keyflip_attach
    add-zle-hook-widget line-finish _keyflip_detach
fi

# Optional direct bindings for a remote shell, tmux or multiple Konsole windows.
_keyflip_word() { _keyflip_apply word keep select }
_keyflip_selection() { _keyflip_apply selection keep select }
_keyflip_case() { _keyflip_apply case keep select }
zle -N keyflip-word _keyflip_word
zle -N keyflip-selection _keyflip_selection
zle -N keyflip-case _keyflip_case
