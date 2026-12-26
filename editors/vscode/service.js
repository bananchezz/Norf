'use strict';
const { execFile } = require('node:child_process');
const os = require('node:os');

const keywords = 'func var for in if else break continue return package import try catch throw true false nil and or not';
const builtins = 'print input assert len type int float bool str dict list range sorted sum min max any all map filter';
const words = [...keywords.split(' ').map(label => ({label, kind:14})),
               ...builtins.split(' ').map(label => ({label, kind:3}))];

function complete(source) {
    const names = new Set();
    for (const match of source.matchAll(/\b(?:func|var)\s+(\w+)|\b(\w+)\s*:=/g)) {
        names.add(match[1] || match[2]);
    }
    return words.concat([...names].map(label => ({label, kind:6})));
}

function diagnostics(text, executable, done) {
    const child = execFile(executable, ['--check', '-'], {
        cwd: os.homedir(), timeout: 5000, windowsHide: true, maxBuffer: 65536
    }, (error, stdout, stderr) => {
        if (!error) return done([]);
        const match = /<stdin>:(\d+):(\d+):\s*([^\r\n]+)/.exec(stderr);
        if (!match) {
            const start = {line:0, character:0};
            return done([{range:{start,end:start},source:'norf',severity:2,
                message:error.code === 'ENOENT' ? 'Install Norf or set norf.executablePath.' : 'Unable to run norf --check.'}]);
        }
        const line = Math.max(0, Number(match[1])-1);
        const row = text.split(/\r\n?|\n/)[line] || '';
        const character = Array.from(row).slice(0, Number(match[2])-1).join('').length;
        const end = Math.min(row.length, character + (row.codePointAt(character)>65535 ? 2 : 1));
        done([{range:{start:{line,character},end:{line,character:end}},source:'norf',severity:1,message:match[3]}]);
    });
    child.stdin.on('error', () => {}); // The checker may exit before stdin is flushed.
    child.stdin.end(text);
    return child;
}

// Coalesce rapid edits and discard replies for stale versions or closed files.
function checker(executable, publish) {
    const jobs = new Map();
    function cancel(uri) {
        const job = jobs.get(uri);
        if (job) {
            jobs.delete(uri);
            clearTimeout(job.timer);
            job.child?.kill();
        }
    }
    return {
        update(uri,text) {
            cancel(uri);
            const job = {};
            jobs.set(uri,job);
            job.timer = setTimeout(() => {
                job.child = diagnostics(text,executable(),items => {
                    if (jobs.get(uri) !== job) return;
                    jobs.delete(uri);
                    publish(uri,items);
                });
            },250);
        },
        close(uri) { cancel(uri); publish(uri,[]); },
        dispose() { for (const key of jobs.keys()) cancel(key); }
    };
}
module.exports = {complete, checker};
