"""Prepare adapters against the pinned upstream snapshot, without editing it."""
from pathlib import Path
import subprocess, re, os, sys
root = Path(__file__).resolve().parents[1]
os.chdir(root)
sdk = Path("upstream")
out = Path("build/generated")
out.mkdir(parents=True, exist_ok=True)
def save(file, text):
    p = out/file
    p.parent.mkdir(parents=True, exist_ok=True)
    raw = text.encode("utf-8")
    if not p.exists() or p.read_bytes()!=raw:
        p.write_bytes(raw)
def cut(s, a, b, replacement=""):
    start=s.index(a)
    return s[:start]+replacement+s[s.index(b, start+len(a)):]
def read(path):
    return Path(path).read_text(encoding="utf-8-sig")
for lib in ["obs","obs-frontend-api","w32-pthreads"]:
    dll = Path(sys.argv[1])/"bin/64bit"/(lib+".dll")
    exp=subprocess.check_output(["dumpbin","/nologo","/exports",dll]).decode(errors="replace")
    names=re.findall(r"^\s*\d+\s+\w+\s+[a-fA-F0-9]{8,}\s+(\S+)", exp, re.M)
    assert len(names)>25, (lib, names[:5])
    save(lib+".def","LIBRARY "+lib+".dll\nEXPORTS\n"+"\n".join(names)+"\n")
    if not (out/(lib+".lib")).exists() or (out/(lib+".def")).stat().st_mtime > (out/(lib+".lib")).stat().st_mtime:
        subprocess.run(["lib","/nologo","/machine:x64","/def:"+lib+".def","/out:"+lib+".lib"],cwd=out,check=True)
save("obsconfig.h","#pragma once\n#define OBS_RELEASE_CANDIDATE 0\n#define OBS_BETA 0\n")
# Probe, rather than assume, the active MSVC locale.
save("probe.cpp",'#include "obsconfig.h"\n')
prefix=subprocess.check_output(["cl","/nologo","/showIncludes","/utf-8","/Zs","probe.cpp"],cwd=out,stderr=subprocess.STDOUT)
dep=next(x for x in prefix.splitlines() if b'obsconfig.h' in x)
prefix=dep[:dep.index(str(out.resolve().drive).encode("ascii"))]
(out/"include-prefix.txt").write_bytes(prefix)
# The pinned source uses two CP1252 accented characters in a credit.
# Normalize it to UTF-8 without dropping the authors' names.
copy=(sdk/'spout-sdk/SPOUTSDK/SpoutGL/SpoutCopy.cpp').read_bytes()
save('SpoutCopy.cpp',copy.decode("cp1252"))
# No nested plugin registration. Keep Spout's sender, hotkeys and profile switching.
s=read(sdk/'spout/source/win-spout.cpp')
s=cut(s,'OBS_DECLARE_MODULE()', 'extern struct obs_source_info')
s=s.replace('#include "ui/win-spout-output-settings.h"','').replace('win_spout_output_settings *spout_output_settings;','')
s=cut(s,'// The output can now','static void spout_obs_event')
s=cut(s,'\t\tsignal_handler_t *handler','\t\toutput_hotkeys = obs_hotkey_pair_register_frontend')
s=cut(s,'\tQAction *menu_action','\tobs_frontend_add_event_callback')
s=s.replace('bool obs_module_load(void)','bool startSpoutModule()')
s=cut(s,'void obs_module_unload()', 'bool spout_output_start(','''void stopSpoutModule(bool exited)
{
    if (!exited) {
        obs_frontend_remove_event_callback(spout_obs_event, nullptr);
        obs_frontend_remove_save_callback(spout_save_event, nullptr);
    }
    if(win_spout_out) spout_obs_event(OBS_FRONTEND_EVENT_EXIT, nullptr);
}

''')
s=s.replace('if (config->auto_start)', 'if (config->auto_start && !qEnvironmentVariableIsSet("RIMLIYA_MANUAL_OUTPUTS"))')
save('spout-adapter.cpp',s.replace('[win_spout]', '[RimliyaSpout]'))
s=read(sdk/'spout/source/win-spout-config.cpp')
s=s.replace('#define SECTION_NAME "win_spout"', '#define SECTION_NAME "RimliyaSpout"')
s=s[:s.index('win_spout_config *win_spout_config::get()')]+'''win_spout_config *win_spout_config::get()
{
    static win_spout_config instance;
    return &instance;
}
'''
save('spout-config.cpp',s)
# Preserve DistroAV transport code and original registration/driver lookup, replace its own dialogs.
src=sdk/'distro/src'
for f in src.glob('*'):
    if f.suffix not in ['.cpp','.h'] or f.name=='plugin-main.cpp': continue
    text=read(f)
    if f.name=='plugin-main.h':
        text=text.replace('#include "forms/output-settings.h"','').replace('extern OutputSettings *output_settings;', '')
    # Keep preferences private to this suite. Transmission state is session-only.
    if f.name=='config.h':
        text=text.replace('Current(bool load = true)', 'Current(bool load = false)')
    if f.name=='config.cpp':
        text=text.replace('#define SECTION_NAME "NDIPlugin"', '#define SECTION_NAME "RimliyaNDI"')
        text=cut(text,'\tProcessCommandLine();','\n}', '\tSetDefaultsToUserStore();')
        text=re.sub(r'\t\t(?:Preview)?OutputEnabled = config_get_bool[^\n]+\n', '',text)
        text=re.sub(r'\t\tconfig_set_bool\(obs_config, SECTION_NAME, PARAM_(MAIN|PREVIEW)_OUTPUT_ENABLED[^\n]+\n', '',text)
    if f.name in ('main-output.cpp','preview-output.cpp'):
        # OBS may deliver stop on a worker. Never update preferences on that thread.
        text=re.sub(r'\tauto config = Config::Current\(\);\n\tconfig->(?:Preview)?OutputEnabled = (true|false);\n\tconfig->Save\(\);\n', '',text)
    if f.name=='ndi-output.cpp':
        # Both callbacks previously dropped the lock before the SDK used the
        # sender. Keep it alive until a synchronous send has consumed OBS memory.
        # No asynchronous consumer can retain a video pointer after OBS reuses it.
        for fields,send in [("!o->frame_width || !o->frame_height","send_send_video_async_v2(o->ndi_sender, &video_frame)"),
                            ("!o->audio_samplerate || !o->audio_channels","send_send_audio_v3(o->ndi_sender, &audio_frame)")]:
            old=f"if (!o->started || {fields})\n\t\treturn;\n\n\tpthread_mutex_lock(&o->ndi_sender_mutex);\n\tif (!o->ndi_sender)"
            assert old in text
            text=text.replace(old, f"pthread_mutex_lock(&o->ndi_sender_mutex);\n\tif (!o->ndi_sender || {fields})")
            text=text.replace("ndiLib->"+send+";", "ndiLib->"+send.replace("_async_v2","_v2")+";\n\tpthread_mutex_unlock(&o->ndi_sender_mutex);")
        text=text.replace("\tpthread_mutex_unlock(&o->ndi_sender_mutex);\n\n\tuint32_t width", "\tuint32_t width")
        text=text.replace("\tpthread_mutex_unlock(&o->ndi_sender_mutex);\n\n\tNDIlib_audio_frame_v3_t", "\tNDIlib_audio_frame_v3_t")
        text=text.replace("\to->ndi_name = name;\n\to->ndi_groups = groups;", """\tbfree((void*)o->ndi_name);
\tbfree((void*)o->ndi_groups);
\to->ndi_name = bstrdup(name);
\to->ndi_groups = bstrdup(groups);""")
        text=text.replace("\tbfree(o);\n}", """\tbfree((void*)o->ndi_name);
\tbfree((void*)o->ndi_groups);
\tif(o->ndi_sender) ndiLib->send_destroy(o->ndi_sender);
\tdelete[] o->conv_buffer;
\tbfree(o);
}""")
        text=text.replace("\treturn o->started;", """\tif(!o->started) {
        if(o->ndi_sender) ndiLib->send_destroy(o->ndi_sender);
        o->ndi_sender=nullptr;
        delete[] o->conv_buffer; o->conv_buffer=nullptr;
    }
    return o->started;""")
    if f.name=='preview-output.cpp':
        # OBS disconnects the output on a helper thread. Do not free its
        # private audio/video queues while that thread may still be using them.
        text=text.replace('if ((context.output) && obs_output_active(context.output)) {','if (context.output && context.video_queue) {')
        text=text.replace('\t\tobs_output_stop(context.output);\n\n\t\tvideo_output_stop(context.video_queue);', """\t\tif(obs_output_active(context.output)) obs_output_stop(context.output);
        for(int i=0; i<500 && obs_output_active(context.output); ++i) os_sleep_ms(2);
        if(obs_output_active(context.output)){
            obs_log(LOG_WARNING,"Preview output still draining, deferring cleanup");
            return;
        }
        video_output_stop(context.video_queue);""")
        text=text.replace('\t\taudio_output_close(context.dummy_audio_queue);','\t\taudio_output_close(context.dummy_audio_queue);\n\t\tcontext.video_queue=nullptr; context.dummy_audio_queue=nullptr; context.current_source=nullptr;')
        text=text.replace('\t\t\tobs_output_stop(context.output);', '\t\t\tpreview_output_stop();')
        text=text.replace('if (obs_output_active(context.output)) {\n\t\t\tobs_log(LOG_DEBUG, "preview_output_close:', 'if (context.video_queue) {\n\t\t\tobs_log(LOG_DEBUG, "preview_output_close:')
        text=text.replace('\t\tobs_output_release(context.output);','\t\tif(context.video_queue) return;\n\t\tobs_output_release(context.output);')
        text=text.replace('\t\tpreview_output_close();','\t\tpreview_output_close();\n\tif(context.output) return;')
        text=text.replace('bstrdup(QT_TO_UTF8(context.ndi_name))', '"Rimliya NDI Preview"')
    if f.name=='main-output.cpp':
        text=text.replace('output_settings, nullptr);\n\tbool is_supported', 'output_settings, nullptr);\n\tobs_data_release(output_settings);\n\tbool is_supported')
    save('ndi/'+f.name,text)
s=read(src/'plugin-main.cpp')
s=cut(s,'#include "forms/output-settings.h"', '#include "main-output.h"')
s=cut(s,'OBS_DECLARE_MODULE()', 'const NDIlib_v6 *ndiLib')
s=cut(s,'OutputSettings *output_settings', 'bool is_version_supported(')
s=cut(s,'bool obs_module_load(void)','const NDIlib_v6 *load_ndilib()\n')
s += '\n'+read(src/'forms/output-settings.cpp').split('void replace_invalid_filename_chars(QString *s)\n{')[-1].split('void OutputSettings::onFormAccepted()')[0]
s=s.replace('\n\n\tif (!s)\n\t\treturn;', '\nvoid replace_invalid_filename_chars(QString *s) {\n\tif (!s)\n\t\treturn;')
assert 'void replace_invalid_filename_chars' in s
s += r'''
QString startNdiModule() {
    Config::Initialize();
    if (qEnvironmentVariableIsSet("RIMLIYA_NO_NDI")) return {};
    ndiLib = load_ndilib();
    if (!ndiLib || !ndiLib->initialize()) { ndiLib=nullptr; return {}; }
    auto v = QRegularExpression(R"((\d+\.\d+(\.\d+)?(\.\d+)?$))").match(ndiLib->version()).captured(1);
    if (!is_version_supported(v.toUtf8().constData(), PLUGIN_MIN_NDI_VERSION)) {
        ndiLib->destroy(); ndiLib=nullptr;
        return {};
    }
    register_plugin_features();
    return v;
}
void stopNdiModule() {
    if (ndiLib) { ndiLib->destroy(); ndiLib=nullptr; }
    delete loaded_lib; loaded_lib=nullptr;
    Config::Destroy();
}
'''
save('ndi/distro-adapter.cpp',s)
# Keep the Bilibili controller and the complete editor; route them through our one dock.
b=sdk/'bili/src'
s=read(b/'plugin-main.cpp')
s=cut(s,'OBS_DECLARE_MODULE()', 'namespace {')
s=cut(s,'constexpr const char *kDockId', 'constexpr const char *kHotkeyGoLive')
s=cut(s,'QPointer<QDockWidget>', 'obs_hotkey_id g_goLiveHotkey')
s=cut(s,'// No-op unless', 'void onFrontendEvent')
s=cut(s,'\t\t// OBS applies','\t\tbreak;')
s=cut(s,'const char *obs_module_name(void)', '\t// data != nullptr', '''QWidget *buildBili(kaibo::LiveController *controller, QWidget *parent)
{
    g_controller = controller;
    g_dock = new kaibo::ui::KaiboDock(controller, parent);
''')
s=s.replace('return true;\n}', 'return g_dock.data();\n}').replace('void obs_module_unload(void)','void stopBili(bool exited)')
s=s.replace('\tobs_frontend_remove_', '\tif (!exited) obs_frontend_remove_')
save('bili-adapter.cpp',s)
# The new dock must not request a remote QR merely on construction or when shown.
s=read(b/'ui/dock.cpp')
s=cut(s,'\tif (page == m_loginPage && isVisible()', '\tif (page != m_loginPage &&')
s=s.replace('theme().followPalette(QApplication::palette())','theme().followPalette(QPalette(property("studioDark").toBool() ? QColor("#15181c") : QColor("#edf0f1")))')
s=s.replace('case QrPhase::Idle:\n\tcase QrPhase::Loading:', '''case QrPhase::Idle:
        m_qr->setPayload({});
        m_qr->setOverlay(QrView::Overlay::Expired, T("Login.Refresh"));
        break;
    case QrPhase::Loading:''')
s=s.replace('QStringLiteral("on-brand"))','QStringLiteral("on-studio"))')
save("bili-dock.cpp",s)
s=read(b/'ui/theme.cpp')
s=s.replace('\t// Icon rasterisation', '\tif (name.isEmpty()) return {};\n\t// Icon rasterisation')
save("bili-theme.cpp",s)
# Do not probe unrelated legacy profiles on startup.
s=read(b/'app/controller.cpp')
s=cut(s,'\t\tm_state.legacyAvailable = m_settings.legacyImport', '\t\tobs_log(LOG_INFO, "no stored', '\t\tm_state.legacyAvailable = false;\n')
save("bili-controller.cpp",s.replace("showing the QR sign-in", "waiting for manual sign-in"))
# Use studio colors inside the Kaibo editor too. Preserve the original Kaibo
# mark and existing warning/error states, including the dark QR overlay.
import json
theme=sdk/"bili/data/theme"
tokens=json.loads(read(theme/"tokens.json"))
values={
    'canvas': ('#15181c','#edf0f1'), 'surface': ('#22262c','#ffffff'),
    'surface-raised': ('#323840','#e9edf0'), 'line': ('#353b42','#d9dfe3'),
    'ink': ('#f4f6f8','#171b21'), 'ink-muted': ('#abb4bf','#58636c'),
    'brand-soft': ('#443c1d','#fff5be'), 'brand-ink': ('#ffe472','#735b00'),
    'focus': ('#ffe472','#1468b6')
}
for token in tokens['color']['tokens']:
    if token['name'] in values:
        a,b2=values[token['name']]
        token["value"]={"dark":a,"light":b2}
        token["usage"]="Rimliya Studio"
for key,col in [('studio','#ffdf35'),('on-studio','#16191d'),('studio-hover','#ffed72'),('studio-pressed','#e1bd12')]:
    tokens['color']['tokens'].append(dict(name=key,value=dict(dark=col,light=col),usage="Rimliya Studio"))
save("theme/tokens.json",json.dumps(tokens,ensure_ascii=False,indent=2))
qss=read(theme/'kaibo.qss')
ix=qss.index('/* The Go Live button')
end=qss.index('/* The action bar',ix)
qss=qss[:ix]+qss[ix:end].replace("brand","studio")+qss[end:]
qss+='\n#KaiboDock QLabel, #KaiboDock QLineEdit, #KaiboDock QPushButton, #KaiboDock QToolButton { font-family: "Microsoft YaHei UI"; }\n'
# The area delegate paints all rows. Keep the viewport, search and scroll bars
# readable when the OBS host has an opposing QListView::item palette or border.
qss=cut(qss,"QFrame#KbPopup QListWidget {","#KaiboDock QMenu {","""
QFrame#KbPopup QLabel, QFrame#KbPopup QLineEdit, QFrame#KbPopup QPushButton {
    font-family: "Microsoft YaHei UI";
}
QFrame#KbPopup QFrame#KbSearch QLineEdit {
    placeholder-text-color: @ink-muted@; selection-background-color: @studio@; selection-color: @on-studio@;
}
QFrame#KbPopup QPushButton:hover { color: @ink@; border-color: @line-strong@; }
QFrame#KbPopup QListWidget {
    background: @surface@; color: @ink@; border: none; padding: 0; margin: 0; outline: none;
    selection-background-color: @brand-soft@; selection-color: @brand-ink@;
}
QFrame#KbPopup QScrollBar:vertical {
    background: transparent; width: 9px; border: none; margin: 0 1px 0 2px;
}
QFrame#KbPopup QScrollBar::handle:vertical {
    background: @line-strong@; border: none; border-radius: 3px; min-height: 26px;
}
QFrame#KbPopup QScrollBar::handle:vertical:hover { background: @ink-muted@; }
QFrame#KbPopup QScrollBar::add-line:vertical, QFrame#KbPopup QScrollBar::sub-line:vertical,
QFrame#KbPopup QScrollBar::add-page:vertical, QFrame#KbPopup QScrollBar::sub-page:vertical {
    height: 0; border: none; background: transparent;
}

""")
save("theme/kaibo.qss",qss)
# Collect each upstream translation table under one OBS lookup, fail closed on collisions.
for lang in ('en-US','zh-CN','zh-TW'):
    entries={}
    for mod in ['bili','spout','distro']:
        f=sdk/mod/'data/locale'/(lang+'.ini')
        if not f.exists(): continue
        for line in read(f).splitlines():
            if not line.strip() or line.lstrip().startswith((';','#')) or '=' not in line: continue
            key=line.split('=',1)[0].strip().lower()
            if key in entries and entries[key]!=line:
                raise RuntimeError(f"Conflicting translation: {lang} {key}")
            entries[key]=line
    save('locale/'+lang+'.ini','\n'.join(entries.values())+'\n')
