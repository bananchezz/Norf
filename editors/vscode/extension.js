'use strict';
const vscode = require('vscode');
const {complete,checker} = require('./service');
exports.activate = context => {
    const diagnostics = vscode.languages.createDiagnosticCollection('norf');
    const config = () => vscode.workspace.getConfiguration('norf').get('executablePath','norf');
    const service = checker(config,(uri,items) => diagnostics.set(vscode.Uri.parse(uri),items.map(item => {
        const {start,end} = item.range;
        const range = new vscode.Range(start.line,start.character,end.line,end.character);
        return new vscode.Diagnostic(range,item.message,item.severity-1);
    })));
    const update = doc => {
        if (doc.languageId === 'norf') service.update(doc.uri.toString(),doc.getText());
    };
    context.subscriptions.push(diagnostics,service,
        vscode.languages.registerCompletionItemProvider('norf',{
            provideCompletionItems(doc) {
                return complete(doc.getText()).map(({label,kind}) => new vscode.CompletionItem(label,kind-1));
            }
        }),
        vscode.workspace.onDidOpenTextDocument(update),
        vscode.workspace.onDidChangeTextDocument(event => update(event.document)),
        vscode.workspace.onDidCloseTextDocument(doc => service.close(doc.uri.toString())),
        vscode.workspace.onDidChangeConfiguration(event => {
            if (event.affectsConfiguration('norf')) vscode.workspace.textDocuments.forEach(update);
        }));
    vscode.workspace.textDocuments.forEach(update);
};
