'use strict';

const vscode = require('vscode');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

function invoke(args, input = '') {
    const local = path.join(os.homedir(), '.local', 'bin', 'keyflip');
    const executable = fs.existsSync(local) ? local : '/usr/bin/keyflip';
    const result = spawnSync(executable, args, {
        input, encoding: 'utf8', timeout: 2500, maxBuffer: 16 * 1024 * 1024
    });
    if (result.status !== 0) throw new Error('Проверьте установку KeyFlip и раскладки US/RU.');
    return result.stdout;
}

let last;
async function edit(action) {
    const editor = vscode.window.activeTextEditor;
    if (!editor || !vscode.window.state.focused) return;
    if (editor.selections.length !== 1) throw new Error('Оставьте один курсор.');
    const doc = editor.document;
    const selection = editor.selection;
    const selected = !selection.isEmpty;
    if ((action === 'word' && selected) || (action === 'selection' && !selected)) return;
    let range = selection;
    if (!selected) {
        const caret = selection.active;
        const prefix = doc.lineAt(caret.line).text.slice(0, caret.character);
        let start = prefix.length;
        while (start && /[ \t]/.test(prefix[start - 1])) start--;
        const end = start;
        while (start && !/\s/u.test(prefix[start - 1])) start--;
        if (start === end) return;
        range = new vscode.Range(new vscode.Position(caret.line, start), caret);
    }
    const input = doc.getText(range);
    const start = doc.offsetAt(range.start);
    const version = doc.version;
    const change = JSON.parse(invoke(['--editor', action], input));
    if (action === 'word' && last?.editor === editor && last.version === version &&
        last.start === start && last.output === input) {
        change.text = last.input;
        change.target = last.target === 'us' ? 'ru' : 'us';
    }
    last = undefined;
    if (!change.text || change.text === input || doc.version !== version ||
        !editor.selection.isEqual(selection) || vscode.window.activeTextEditor !== editor ||
        !vscode.window.state.focused) return;
    const ok = await editor.edit(builder => builder.replace(range, change.text));
    if (!ok) throw new Error('Документ изменился. Замена отменена.');
    if (editor !== vscode.window.activeTextEditor || !vscode.window.state.focused) return;
    const end = doc.positionAt(start + change.text.length);
    if (doc.getText(new vscode.Range(range.start, end)) !== change.text) return;
    editor.selection = new vscode.Selection(selected && change.reselect ? range.start : end, end);
    if (action === 'word')
        last = {editor, version: doc.version, start, input, output: change.text, target: change.target};
    if (change.switchLayout) invoke(['--layout', change.target]);
}

async function terminal(action) {
    const term = vscode.window.activeTerminal;
    // A shell that is still starting must not receive the command later.
    const started = Date.now();
    const pid = await term?.processId;
    if (Date.now() - started > 100) return;
    if (!pid || vscode.window.activeTerminal !== term || !vscode.window.state.focused ||
        vscode.env.remoteName) throw new Error('Требуется локальная вкладка zsh.');
    try {
        invoke(['--terminal', action, String(pid)]);
    } catch {
        throw new Error('Откройте новую локальную вкладку zsh с подключённым keyflip.zsh.');
    }
}

exports.activate = context => {
    let queue = Promise.resolve();
    for (const action of ['word', 'selection', 'case']) {
        context.subscriptions.push(vscode.commands.registerCommand('keyflip.' + action, args => {
            const warn = error => { void vscode.window.showWarningMessage('KeyFlip: ' + error.message); };
            if (!vscode.window.state.focused) return;
            if (args?.terminal) return terminal(action).catch(warn);
            // Search boxes and chat drafts are outside the TextEditor API.
            // Never use the active file as a substitute for the focused field.
            if (args?.field) {
                try { invoke(['--code-field', action]); }
                catch (error) { warn(error); }
                return;
            }
            const editor = vscode.window.activeTextEditor;
            const selection = editor?.selection;
            const version = editor?.document.version;
            queue = queue.then(() => {
                if (!vscode.window.state.focused) return;
                if (editor && editor === vscode.window.activeTextEditor &&
                    editor.selection.isEqual(selection) &&
                    (editor.document.version === version ||
                     (last?.editor === editor && last.version === editor.document.version))) {
                    return edit(action);
                }
            }).catch(warn);
            return queue;
        }));
    }
    context.subscriptions.push(vscode.workspace.onDidChangeTextDocument(event => {
        if (last?.editor.document === event.document && last.version !== event.document.version)
            last = undefined;
    }));
    context.subscriptions.push(vscode.window.onDidChangeActiveTextEditor(() => { last = undefined; }));
};
