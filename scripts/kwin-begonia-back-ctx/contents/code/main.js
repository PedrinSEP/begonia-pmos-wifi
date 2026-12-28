function report(w) {
    if (!w) {
        callDBus('org.begonia.AndroidBackOverlay', '/org/begonia/BackContext',
                 'org.begonia.BackContext', 'Update', '', '', false, false);
        callDBus('org.begonia.ClipboardBar', '/org/begonia/ClipboardBar',
                 'org.begonia.ClipboardBar', 'SetActiveClass', '');
        return;
    }
    var cls = w.resourceClass ? String(w.resourceClass) : '';
    var cap = w.caption ? String(w.caption) : '';
    var isDlg = Boolean(w.dialog);
    var isMod = Boolean(w.modal);
    callDBus('org.begonia.AndroidBackOverlay', '/org/begonia/BackContext',
             'org.begonia.BackContext', 'Update', cls, cap, isDlg, isMod);
    callDBus('org.begonia.ClipboardBar', '/org/begonia/ClipboardBar',
             'org.begonia.ClipboardBar', 'SetActiveClass', cls);
}
workspace.windowActivated.connect(report);
if (workspace.activeWindow) {
    report(workspace.activeWindow);
}
