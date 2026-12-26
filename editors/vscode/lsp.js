'use strict';
// Standalone language server for editors using stdio and full text sync.
const {complete,checker} = require('./service');
const files = new Map();
function send(message) {
    const body = JSON.stringify({jsonrpc:'2.0',...message});
    process.stdout.write('Content-Length: '+Buffer.byteLength(body)+'\r\n\r\n'+body);
}
const service = checker(() => process.argv[2] || 'norf', (uri,diagnostics) =>
    send({method:'textDocument/publishDiagnostics',params:{uri,diagnostics}}));
let stopped = false;
function handle({id,method,params}) {
    const uri = params?.textDocument?.uri;
    switch (method) {
        case 'initialize':
            return send({id,result:{capabilities:{textDocumentSync:1,completionProvider:{}}}});
        case 'shutdown':
            stopped = true;
            service.dispose();
            return send({id,result:null});
        case 'exit': process.exit(stopped ? 0 : 1); break;
        case 'textDocument/didOpen':
            files.set(uri,params.textDocument.text);
            return service.update(uri,files.get(uri));
        case 'textDocument/didChange':
            files.set(uri,params.contentChanges.at(-1).text);
            return service.update(uri,files.get(uri));
        case 'textDocument/didClose':
            files.delete(uri);
            return service.close(uri);
        case 'textDocument/completion': return send({id,result:complete(files.get(uri)||'')});
        default: if (id !== undefined) send({id,error:{code:-32601,message:'Method not found'}});
    }
}
let input = Buffer.alloc(0);
process.stdin.on('data',chunk => {
    input = Buffer.concat([input,chunk]);
    for (;;) {
        const end = input.indexOf('\r\n\r\n');
        if (end < 0 && input.length <= 8192) return;
        const header = input.subarray(0,end).toString('ascii');
        const size = Number(/^Content-Length:\s*(\d+)\s*$/im.exec(header)?.[1]);
        if (end < 0 || !Number.isInteger(size) || size > 32*1024*1024) process.exit(1);
        if (input.length < end+4+size) return;
        const body = input.subarray(end+4,end+4+size);
        input = input.subarray(end+4+size);
        try { handle(JSON.parse(body.toString())); }
        catch { send({id:null,error:{code:-32600,message:'Invalid request'}}); }
    }
});
process.stdin.on('end',() => service.dispose());
