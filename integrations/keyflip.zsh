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
}

_keyflip_check_repeat() {
    [[ -n ${_keyflip_current:-} ]] || return 0
    if (( CURSOR != _keyflip_cursor || REGION_ACTIVE )) ||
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
    local -i begin end selected=0
    local -a args
    [[ $op == word ]] || _keyflip_forget
    if (( REGION_ACTIVE == 1 && MARK != CURSOR )); then
        [[ $op == word ]] && return 0
        (( begin = MARK < CURSOR ? MARK : CURSOR ))
        (( end = MARK > CURSOR ? MARK : CURSOR ))
        selected=1
    else
        [[ $op == selection ]] && return 0
        stem=${LBUFFER%%[[:blank:]]#}
        [[ -n $stem ]] || return 0
        part=${stem##*[[:space:]]}
        [[ -n $part ]] || return 0
        (( end = ${#stem}, begin = end - ${#part} ))
    fi
    part=${BUFFER[begin+1,end]}
    if [[ $op == word && -n ${_keyflip_current:-} && $part == "$_keyflip_current" ]] &&
        (( begin == _keyflip_start && CURSOR == _keyflip_cursor )); then
        # A second conversion is ambiguous for mixed alphabets and punctuation.
        # Swap the exact pair while the same word is still under the caret.
        result=$_keyflip_previous
        [[ $_keyflip_target == us ]] && target=ru || target=us
        if [[ $flags == switch ]]; then
            command "$_keyflip_bin" --layout "$target" || return 1
        fi
    else
        _keyflip_forget
        [[ $flags == switch ]] && args+=(--switch)
        [[ ${4:-} == ru ]] && args+=(--ru)
        [[ $op == word ]] && args+=(--report-layout)
        # Keep trailing line breaks across the command substitution.
        result=$(print -rn -- "$part" | command "$_keyflip_bin" --filter "$op" "${args[@]}" && print -rn .) || return 1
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
        if [[ $op == word ]]; then
            typeset -g _keyflip_previous="$part" _keyflip_current="$result" _keyflip_target="$target"
            typeset -gi _keyflip_start=$begin _keyflip_cursor=$CURSOR
        fi
    fi
}

_keyflip_receive() {
    local op flags keep layout
    read -r -u "$1" op flags keep layout || return
    case $op in
        word|selection|case|invert)
            _keyflip_apply "$op" "$flags" "$keep" "$layout" ||
                zle -M "KeyFlip: проверьте доступность раскладок US и RU."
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
