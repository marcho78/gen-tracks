// These tests use the production QML, desktop bridge and audio decoder. Only
// the GPU and desktop file chooser are replaced, at their message boundaries.
#include <QClipboard>
#include <QDateTime>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusInterface>
#include <QDBusMessage>
#include <QDesktopServices>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QMimeData>
#include <QAudioDevice>
#include <QMediaDevices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QProcess>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtTest>

#include "artwork.h"
#include "backend.h"
#include "filepicker.h"
#include "programfeed.h"
#include "theme.h"
#include "translator.h"

class Picker final : public FilePicker {
public:
    bool multi = false;
    QUrl saved;
    void openAudio(bool multiple) override { multi = multiple; }
    void openArtwork() override { multi = false; }
    void openVideo() override { multi = false; }
    void openLyrics() override { multi = false; }
    void saveAudio(const QUrl &url) override { saved = url; }
    void folder(const QString &) override {}
};

static QQuickItem *findItem(QQuickItem *root, const QString &name) {
    for (auto *child : root->childItems()) {
        if (child->objectName() == name && child->isVisible())
            return child;
        if (auto *match = findItem(child, name))
            return match;
    }
    return nullptr;
}

class StudioTests : public QObject {
    Q_OBJECT

    QTemporaryDir temp;
    QString sample;
    Picker picker;
    std::unique_ptr<Translator> translator;
    std::unique_ptr<Theme> theme;
    std::unique_ptr<Backend> backend;
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *window = nullptr;
    QStringList warnings;
    QList<QVariantMap> commands;
    QVariantMap tracks, recipe, status;

    void receive(QString kind, QVariant value) {
        backend->receive({{"event", kind}, {"value", value}});
    }
    QVariantMap last(const QString &op) const {
        for (auto i = commands.crbegin(); i != commands.crend(); ++i)
            if (i->value("op") == op) return *i;
        return {};
    }
    QQuickItem *item(const QString &name) {
        return findItem(window->contentItem(), name);
    }
    bool click(const QString &name, double x = 0.5) {
        auto *target = item(name);
        if (!target || !target->isEnabled() || target->width() < 1 || target->height() < 1) {
            qWarning() << "Missing, hidden or disabled" << name;
            return false;
        }
        const auto pos = target->mapToScene(QPointF(x * target->width(), target->height() * 0.5)).toPoint();
        if (!window->geometry().size().isValid() || !QRect(QPoint(0,0), window->size()).contains(pos))
            return false;
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, pos);
        QTest::qWait(24);
        return true;
    }
    void type(const QByteArray &text) {
        for (auto ch : text)
            QTest::keyClick(window, ch);
    }
    void control(Qt::Key key) { QTest::keyClick(window, key, Qt::ControlModifier); }
    bool popup(const QString &name) {
        auto *obj = window->findChild<QObject *>(name);
        return obj && obj->property("opened").toBool();
    }
    bool clickOption(const QString &label) {
        const auto menu = window->findChild<QObject *>("options");
        if (!menu) return false;
        const auto choices = menu->property("choices").value<QJSValue>();
        for (int i=0; i<choices.property("length").toInt(); ++i)
            if (choices.property(i).property("label").toString() == label)
                return click("choice" + QString::number(i));
        return false;
    }
    bool modal() const { return window->property("modalOpen").toBool(); }
    bool playing() {
        // The main controls stay loaded, but are hidden during full-screen playback.
        auto *bar=window->findChild<QQuickItem *>("player");
        return bar && bar->property("playing").toBool();
    }
    QObject *showQueue() const {return window->findChild<QObject *>("broadcastQueue");}
    bool showPlaying() const {return showQueue()&&showQueue()->property("playing").toBool();}
    int showTrack() const {return showQueue()->property("idNow").toInt();}
    QVariantList showOrder() const {
        return showQueue()->property("saved").value<QJSValue>().toVariant().toList();
    }
    bool addToShow(int id=1,QString kind="tracks"){
        return click("broadcastQueueAdd")&&QTest::qWaitFor([&]{return popup("broadcastQueuePicker");})&&
            (kind=="tracks"||click("broadcastBrowse"+kind))&&
            QTest::qWaitFor([&]{return item((kind=="playlists"?"broadcastAppendList":"broadcastAppend")+QString::number(id));})&&
            click((kind=="playlists"?"broadcastAppendList":"broadcastAppend")+QString::number(id))&&
            QTest::qWaitFor([&]{return !modal();});
    }
    bool addMorning(){return addToShow(7,"playlists");}
    void meterFixture() {
        // Exercise the full meter range with deterministic test noise in an
        // isolated audio session. Never play it over the listener's speakers.
        if (!qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED") ||
            QMediaDevices::defaultAudioOutput().description()!="Isolated Gen Tracks Test") return;
        const auto probe=temp.filePath("meter.flac");
        if (!QFile::exists(probe)) {
            QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-loglevel","error","-f","lavfi","-i",
                "anoisesrc=color=pink:amplitude=0.8:r=48000:seed=805","-ac","2","-t","62",probe}),0);
        }
        QVariantList songs;
        for(const auto &song:tracks["tracks"].toList()) {
            auto row=song.toMap();
            row["path"]=probe;
            row["wave"]=QString("49CQL>LZMZTKJNFaMBbDScMTPLOUYWRZVJjJHCGbFZXUSNUZJoPHKOTVCPBA613").repeated(5);
            songs<<row;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
    }
    void inputFixture(QProcess &source,int freq,bool mic=false,const QString &label="Browser") {
        const auto server="unix:"+qEnvironmentVariable("XDG_RUNTIME_DIR")+"/pulse/native";
        QCOMPARE(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER"),server);
        QCOMPARE(qEnvironmentVariable("PULSE_SERVER"),server);
        QCOMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
        const auto file=temp.filePath(QString("input-%1.raw").arg(freq));
        if(!QFile::exists(file))
            QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                QString("sine=frequency=%1:sample_rate=48000:duration=45").arg(freq),"-ac","2","-f","f32le",file}),0);
        source.setStandardInputFile(file);
        if(mic)
            source.start("pw-play",{"--raw","--rate","48000","--format","f32","--channels","2",
                "--latency","20ms","-P","{ media.class=Audio/Source node.name=GT_Mic "
                "node.description=\"Studio microphone\" node.virtual=true }","-"});
        else
            source.start("pacat",{"--server="+server,"--device=GT_Test","--client-name="+label,
                "--raw","--rate=48000","--format=float32le","--channels=2","--latency-msec=20"});
        QVERIFY(source.waitForStarted(2000));
    }
    void page(const QString &name) { QTRY_COMPARE(window->property("page").toString(), name); }
    void enableCloud() {
        auto model = [](QString id, QString name, QString provider, int lo, int hi, int rate, bool ref=false) {
            return QVariantMap{{"id",id},{"name",name},{"provider",provider},{"min",lo},{"max",hi},
                 {"reference",ref},{"priceCents",rate?QVariant(rate):QVariant()}};
        };
        status["cloud"]=QVariantList{
            model("ace-cloud","ACE Music 1.0","ace",30,360,12),
            model("ace-cloud-1.1","ACE Music 1.1 Preview","ace",30,360,15),
            model("ace-hermes","ACE Music · Agent DJ","hermes",30,480,0),
            model("lyria-4","Google Lyria 4","lyria",45,300,10,true),
            model("lyria-3.5","Google Lyria 3.5","lyria",30,180,8),
            model("lyria-clip","Google Lyria 3 Clip","lyria",30,30,4),
            model("elevenlabs","Eleven Music 2.5","elevenlabs",3,600,0),
            model("elevenlabs-v2","Eleven Music 2","elevenlabs",3,600,0)
        };
        receive("status",status);
    }
    void account(QString id,bool configured=true,bool verified=true) {
        backend->receive({{"event","cloud"},{"provider",id},{"configured",configured},{"connected",verified}});
    }
    void capture(const QString &name) {
        const auto dir = qEnvironmentVariable("GEN_TRACKS_TEST_SHOTS");
        if (dir.isEmpty()) return;
        QTest::qWait(170);
        QVERIFY(window->grabWindow().save(dir + "/" + name + ".png"));
    }
    void artworkModels(bool ready=true,QString selected="flux",bool automatic=false) {
        QVariantList images;
        for (QString id : {QString("flux"),QString("qwen-image")}) {
            images << QVariantMap{{"id",id},{"artwork",true},{"ready",ready},{"enabled",ready},
                {"name",id=="flux"?"FLUX.2 klein 4B":"Qwen-Image Q4"},{"path","~/Models/Gen-Tracks/artwork"},
                {"downloadBytes",id=="flux"?5293871164LL:18002625734LL},{"runtimeBytes",0},
                {"hardware",QStringList{"cpu","amd","intel","nvidia","vulkan"}},{"bundled",true},{"compatible",true},
                {"device",QVariantMap{{"backend","Vulkan"},{"name","Example AMD GPU"}}},
                {"spaceNeeded",5500000000LL},{"spaceFree",95000000000LL}};
        }
        status["artworkModels"]=images;
        status["artwork"]=QVariantMap{{"model",selected},{"automatic",automatic}};
        receive("status",status);
        QTest::qWait(50);
    }
    void coverInfo(QVariant saved={}) {
        backend->receive({{"event","coverInfo"},{"token",last("coverInfo")["token"]},{"saved",saved},
            {"suggestion","A lone figure in a yellow jacket above the ocean at twilight. A glowing red sun on the horizon."}});
        QTest::qWait(40);
    }
    QVariantMap sampleCover(QString model="flux") {
        return {{"model",model},{"prompt","Morning fog"},{"seconds",model=="flux"?11.2:206.5},
                {"seed",7442},{"id",model=="flux"?"1111111111111111":"2222222222222222"},
                {"path",temp.filePath(model+".png")}};
    }
    void finishCover(QString model="flux") {
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",sampleCover(model)}});
        QTest::qWait(45);
    }

    QString movieFixture(bool sound=true){
        const auto path=temp.filePath(sound?"Night drive.mp4":"Portrait.MP4");
        if(QFile::exists(path))return path;
        QStringList args{"-nostdin","-loglevel","error","-f","lavfi","-i",
            sound?"testsrc2=size=640x360:rate=30,drawbox=0:0:96:52:0x3bd4c3:t=fill,"
                  "drawbox=544:308:96:52:0xec6da8:t=fill":"color=c=0x219bc2:s=270x480:r=25"};
        if(sound)args<<QStringList{"-f","lavfi","-i","sine=f=2500:sample_rate=44100","-c:a","aac"};
        args<<QStringList{"-c:v","libx264","-preset","ultrafast","-pix_fmt","yuv420p","-t","3.2",path};
        return QProcess::execute("ffmpeg",args)==0?path:QString();
    }
    void voiceFixture(const QString &audio={},double duration=3.5){
        const auto file=audio.isEmpty()?temp.filePath("station-id.flac"):audio;
        if(audio.isEmpty()&&!QFile::exists(file)){
            const bool isolated=qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED")&&
                QMediaDevices::defaultAudioOutput().description()=="Isolated Gen Tracks Test";
            const auto source=isolated?"sine=frequency=3400:sample_rate=48000":"anullsrc=channel_layout=stereo:sample_rate=48000";
            QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",source,
                "-ac","2","-t",QString::number(duration),file}),0);
        }
        auto songs=tracks["tracks"].toList();
        const QStringList titles{"Night Radio","Station ID","Back in five","Weather update","Good morning","Sign off"};
        for(int i=0;i<titles.size();++i){
            auto t=songs[0].toMap();
            auto meta=t["meta"].toMap();
            meta["title"]=titles[i];meta["artist"]="Alex";meta["genre"]="Voice-over";
            meta["kind"]="speech";meta["bpm"]=0;meta["key"]="";meta["cover"]=i;
            t["id"]=7+i;t["source"]="voice";t["path"]=file;t["meta"]=meta;
            t["duration"]=duration;t["added"]=1770001000000LL-i*60000;
            auto r=recipe;r["model"]="kokoro";r["instrumental"]=false;
            r["lyrics"]="You are listening to Night Radio.";t["recipe"]=r;
            songs<<t;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
        status["podcast"]=QVariantMap{{"engines",QVariantList{
            QVariantMap{{"id","kokoro"},{"name","Kokoro"},{"ready",true},{"voices",QStringList{"af_heart","bf_emma"}}},
            QVariantMap{{"id","qwen"},{"name","Qwen3-TTS"},{"ready",true},{"voices",QStringList{"aiden","vivian"}}}}}};
        receive("status",status);
    }
    void boardFixture(){
        const QVariantMap board{{"name","Night shift"},{"pads",QVariantList{7,8,9,10,11,12}}};
        const QVariantMap boards{{"index",0},{"boards",QVariantList{board}},{"expanded",true}};
        backend->receive({{"event","draft"},{"value",QVariantMap{{"volume",0.}}},{"voiceBoards",boards}});
    }
    QVariantList savedPads()const{
        const auto saved=last("voiceBoards").value("value").toMap();
        return saved["boards"].toList().value(saved["index"].toInt()).toMap()["pads"].toList();
    }
    void voiceLibrary(QVariantList members,QVariantList cues={}){
        tracks["playlists"]=QVariantList{QVariantMap{{"id",7},{"name","Morning"},{"members",members},{"cues",cues}}};
        receive("library",tracks);
    }

signals:
    void creditLinkOpened(const QUrl &url);

private slots:
    void initTestCase() {
        Q_INIT_RESOURCE(studio);
        QQuickStyle::setStyle("Material");
        QVERIFY(temp.isValid());
        sample = temp.filePath("quiet recording.flac");
        // Actual stereo FLAC, silent even if the volume setting regresses.
        QCOMPARE(QProcess::execute("ffmpeg", {"-nostdin", "-loglevel", "error", "-f", "lavfi",
            "-i", "anullsrc=channel_layout=stereo:sample_rate=48000", "-t", "62", sample}), 0);
    }
    void init() {
        engine.reset();
        warnings.clear();
        commands.clear();
        translator = std::make_unique<Translator>(temp.filePath("language"));
        QCoreApplication::installTranslator(translator.get());
        theme = std::make_unique<Theme>(temp.path());
        backend = std::make_unique<Backend>(Hooks{}, &picker, nullptr,
            QCoreApplication::applicationDirPath()+"/gen-tracks");
        engine = std::make_unique<QQmlApplicationEngine>();
        installArtwork(*engine);
        connect(engine.get(), &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &e : errors) warnings << e.toString();
        });
        connect(backend.get(), &Backend::sent, this, [&](const QVariantMap &m) {
            // Round-trip exactly what Rust receives.
            commands << QJsonDocument::fromJson(QJsonDocument::fromVariant(m).toJson()).toVariant().toMap();
        });
        engine->rootContext()->setContextProperty("translator", translator.get());
        engine->rootContext()->setContextProperty("theme", theme.get());
        engine->rootContext()->setContextProperty("backend", backend.get());
        engine->load(QUrl("qrc:/Main.qml"));
        QVERIFY2(!engine->rootObjects().isEmpty(), qPrintable(warnings.join('\n')));
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().at(0));
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        QVariantMap flash{{"steps", 16}, {"guidance", 1.0}, {"temperature", 1.0}, {"top_p", 0.95},
                         {"top_k", 100}, {"sampler", "midpoint"}, {"shift", 1.0}, {"thinking", true},
                         {"streaming", true}, {"normalize", true}, {"meter", ""}};
        auto turbo = flash;
        turbo["steps"] = 8;
        turbo["sampler"] = "ode";
        turbo["shift"] = 3.0;
        auto xl = turbo;
        xl["steps"] = 50;
        xl["guidance"] = 7.0;
        QVariantMap settings{{"flash", flash}, {"turbo", turbo}, {"xl-sft", xl}};
        status = {{"config", QVariantMap{{"models", temp.path()}, {"music", temp.path()}}},
                  {"genres",QStringList{"Progressive House","House","Techno","Trance","EDM","Pop","Rap","Instrumental"}},
                  {"storage", temp.path()},
                  {"stems", QVariantMap{{"ready",true},{"path",temp.path()}}},
                  {"assistant",QVariantMap{{"small",true},{"large",true}}},
                  {"options", QVariantMap{{"tuning", settings}, {"defaults", settings}}},
                  {"models", QVariantList{
                        QVariantMap{{"id", "flash"}, {"name", "ACE Music Flash"}, {"ready", true}, {"reason", ""}},
                        QVariantMap{{"id", "turbo"}, {"name", "ACE-Step Turbo"}, {"ready", true}, {"reason", ""}},
                        QVariantMap{{"id", "xl-sft"}, {"name", "ACE-Step XL SFT"}, {"ready", true}, {"reason", ""}}
                  }}};
        receive("status", status);
        recipe = {{"title", "Night lights"}, {"model", "flash"}, {"genre", "Electronic"},
                  {"prompt", "Bright arpeggios"}, {"lyrics", ""}, {"key", "D minor"}, {"language", "en"},
                  {"instrumental", true}, {"seconds", 62}, {"bpm", 90}, {"seed", 501}, {"settings", flash}};
        QVariantMap metadata{{"title", "Night lights"}, {"genre", "Electronic"}, {"artist", "Studio"},
                          {"album", ""}, {"notes", ""}, {"tags", "warm, slow"}, {"bpm", 90},
                          {"key", "D minor"}, {"cover", 1}, {"favorite", false}, {"trashed", false}};
        QVariantList songs;
        const QStringList titles{"Night lights", "High tide", "Dawn", "In the woods", "First rain", "Night ride"};
        for (int i = 0; i < titles.size(); ++i) {
            metadata["title"] = titles[i];
            metadata["cover"] = i;
            metadata["genre"] = i%2 ? "Ambient" : "Electronic";
            metadata["favorite"] = i==1;
            songs << QVariantMap{{"id", i+1}, {"path", sample}, {"added", 1770000000000LL - i*60000},
                        {"played", 0}, {"plays", 0}, {"source", "generated"}, {"meta", metadata},
                        {"recipe", recipe}, {"duration", 62.0}, {"format", "FLAC"}, {"channels", 2},
                        {"sample_rate", 48000}, {"bytes", 2048}, {"wave", QString("myphzbvpsht").repeated(36)}};
        }
        tracks = {{"tracks", songs},
                  {"playlists", QVariantList{QVariantMap{{"id", 7}, {"name", "Morning"}, {"members", QVariantList{2,1}}}}},
                  {"presets", QVariantList{QVariantMap{{"id", 45}, {"name", "Mood"}, {"recipe", recipe}}}},
                  {"undo", true}, {"redo", false}};
        receive("library", tracks);
        receive("queue", QVariantMap{{"jobs", QVariantList{}}, {"paused", false}});
        receive("draft", QVariantMap{{"volume", 0.0}});
        QTRY_VERIFY(item("track0"));
        QTest::qWait(40);
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }
    void cleanup() {
        engine.reset();
        backend.reset();
        theme.reset();
        QCoreApplication::removeTranslator(translator.get());
        translator.reset();
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
    }

    void managedScriptWriters() {
        window->resize(1290,850);
        const auto writer=[](QString id,QString name,QString author,qlonglong size,bool ready) {
            QVariantList sizes{8192,16384,32768};
            if(id=="neutrino-2") sizes.append(65536);
            return QVariantMap{{"id",id},{"name",name},{"provider",author},{"bytes",size},
                {"contexts",sizes},{"ready",ready},{"downloadBytes",ready?0LL:size},
                {"url","https://huggingface.co/"},{"license","Example license"}};
        };
        QVariantList writers{
            writer("neutrino-2","Neutrino-2","Fermion Research",4795427584LL,true),
            writer("gemma-4-e4b","Gemma 4 E4B","Google",5154941280LL,false),
            writer("qwen3-4b","Qwen3 4B","Qwen",2497280256LL,true),
            writer("qwen2.5-vl-7b","Qwen2.5 VL 7B","Qwen",4683072512LL,true),
            writer("llama-3.2-3b","Llama 3.2 3B","Meta",2019377696LL,true)
        };
        auto publish=[&](){
            status["podcast"]=QVariantMap{{"engines",QVariantList{}},{"writers",QVariantMap{{"managed",true},{"local",true}}},
                                         {"localWriters",writers}};
            receive("status",status);
        };
        publish();
        control(Qt::Key_0);
        page("podcast");
        QVERIFY(click("podcastTopicInput"));
        type("Welcome to Platform Radio. Tell us about a missing blue umbrella.");
        // A first draft without Omarchy text services opens the picker.
        QVERIFY(click("podcastGenerate"));
        QTRY_VERIFY(popup("podcastWriterDialog"));
        QTRY_VERIFY(item("writerContext65536"));
        QVERIFY(click("writerContext32768"));
        capture("local-writer");
        QVERIFY(click("omarchyTextModel"));
        QTRY_VERIFY(popup("options"));
        capture("local-writer-list");
        QVERIFY(clickOption("Gemma 4 E4B"));
        QTRY_VERIFY(!item("writerContext65536"));
        QTRY_COMPARE(item("podcastWriterDialogAccept")->property("text").toString(),"Set up");
        capture("local-writer-setup");
        QVERIFY(click("podcastWriterDialogAccept"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!last("local").isEmpty());
        auto call=last("local");
        const auto setup=call["task"].toMap()["request"].toMap();
        QCOMPARE(setup["action"].toString(),"installWriter");
        QCOMPARE(setup["model"].toString(),"gemma-4-e4b");
        QTRY_VERIFY(!window->findChild<QObject *>("confirm")->property("visible").toBool());
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{}}});
        writers[1]=writer("gemma-4-e4b","Gemma 4 E4B","Google",5154941280LL,true);
        publish();
        QTRY_COMPARE(item("podcastWriterDialogAccept")->property("text").toString(),"Use writer");
        QVERIFY(click("writerContext16384"));
        QTRY_VERIFY(item("writerContext16384")->property("active").toBool());
        capture("local-writer-ready");
        QVERIFY(click("repairWriter"));
        QTRY_VERIFY(popup("confirm"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!window->findChild<QObject *>("confirm")->property("visible").toBool());
        QCOMPARE(last("local")["token"],call["token"]);
        QVERIFY(click("podcastWriterDialogAccept"));
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(item("podcastWriter")->property("text").toString(),"Gemma 4 E4B");
        QVERIFY(click("podcastGenerate"));
        QTRY_VERIFY(last("local")["token"]!=call["token"]);
        const auto request=last("local")["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"write");
        QVERIFY(!request["allowNetwork"].toBool());
        const auto project=request["project"].toMap();
        QCOMPARE(project["model"].toString(),"gemma-4-e4b");
        QCOMPARE(project["writer"].toString(),"managed");
        QCOMPARE(project["writerContext"].toInt(),16384);
        QVERIFY(project["endpoint"].toString().isEmpty());
        QVERIFY(click("stopPodcast"));
        QCOMPARE(last("stopLocal")["token"],last("local")["token"]);
        QVERIFY(click("podcastGenerate"));
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},
                          {"error","Gemma 4 E4B needs more GPU memory. Close other local models or select a smaller context."}});
        QTRY_VERIFY(popup("error"));
        QCOMPARE(window->findChild<QObject *>("error")->property("heading").toString(),"Gemma 4 E4B ran out of GPU memory");
        QVERIFY(item("failureAdvice")->property("text").toString().contains("smaller context"));
        QVERIFY(!item("failureAdvice")->property("text").toString().contains("track"));
        QVERIFY(click("errorAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("podcastWriter"));
        QTRY_VERIFY(popup("podcastWriterDialog"));
        QTRY_VERIFY(item("writerContext16384")->property("active").toBool());
        window->resize(875,620);
        capture("local-writer-compact");
    }

    void podcastStudio() {
        window->resize(1290,850);
        const QVariantList engines{
            QVariantMap{{"id","kokoro"},{"name","Kokoro"},{"voices",QStringList{"af_heart","am_michael","bf_emma"}},{"ready",true},{"bytes",353746785}},
            QVariantMap{{"id","qwen"},{"name","Qwen3-TTS · 0.6B"},{"voices",QStringList{"ryan","aiden","vivian"}},{"ready",true},{"bytes",2498383610LL}},
            QVariantMap{{"id","chatterbox"},{"name","Chatterbox Turbo"},{"voices",QStringList{"default","ember","harbor"}},{"ready",true},{"bytes",2987680596LL}}
        };
        status["podcast"]=QVariantMap{{"engines",engines},{"writers",QVariantMap{{"omarchy",true},{"ollama",true},{"codex",true}}}};
        receive("status",status);
        control(Qt::Key_0);
        page("podcast");
        QVERIFY(click("podcastHosts3"));
        QVERIFY(click("podcastTitle"));
        type("Night Window Radio");
        QVERIFY(click("podcastTopicInput"));
        type("A late night show about the everyday sounds we miss when the city falls asleep.");
        QTRY_VERIFY(!last("podcastDraft").isEmpty());
        const auto first=last("podcastDraft").value("value").toMap();
        QCOMPARE(first.value("title").toString(),"Night Window Radio");
        QCOMPARE(first.value("hosts").toList().size(),3);
        QVERIFY(first.value("topic").toString().startsWith("A late night"));
        capture("podcast");
        QVERIFY(click("podcastTab1"));
        QTRY_VERIFY(item("hostEngine1"));
        QVERIFY(click("hostEngine1"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("hostEngine2"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice2"));
        QTRY_VERIFY(!modal());
        capture("podcast-voices");
        QVERIFY(click("previewHost1"));
        auto call=last("local");
        auto request=call["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"sample");
        QCOMPARE(request["host"].toMap()["engine"].toString(),"qwen");
        QVERIFY(click("stopPodcast"));
        QCOMPARE(last("stopLocal").value("token"),call["token"]);
        QVERIFY(click("previewHost1"));
        const auto preview=last("local")["token"];
        QVERIFY(click("navStudio"));
        QTRY_COMPARE(last("stopLocal").value("token"),preview);
        QCOMPARE(last("closeEdit").value("token"),preview);
        QVERIFY(click("navPodcast"));
        page("podcast");
        QVERIFY(click("podcastEngines"));
        QTRY_VERIFY(popup("speechEngines"));
        capture("podcast-engines");
        QVERIFY(click("speechEnginesAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("podcastTab0"));
        QVERIFY(click("podcastWriter"));
        QTRY_VERIFY(popup("podcastWriterDialog"));
        call=last("local");
        QVariantMap local{{"id","example"},{"name","Local text"},{"state","inactive"}};
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{{"models",QVariantList{local}}}}});
        QTRY_VERIFY(item("writerStart"));
        capture("podcast-writer");
        QVERIFY(click("writerChoice"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Codex"));
        QTRY_VERIFY(!window->findChild<QObject *>("options")->property("visible").toBool());
        QTRY_VERIFY(item("podcastWriterDialogAccept")->isEnabled());
        QVERIFY(click("podcastWriterDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("podcastGenerate"));
        QTRY_VERIFY(popup("confirm"));
        QCOMPARE(last("local")["token"],call["token"]);
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!modal());
        call=last("local");
        request=call["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"write");
        QVERIFY(request["allowNetwork"].toBool());
        QCOMPARE(request["project"].toMap()["writer"].toString(),"codex");
        const QVariantList segments{
            QVariantMap{{"kind","talk"},{"host",1},{"text","When the last train leaves, which sound takes its place?"},{"placement","after"}},
            QVariantMap{{"kind","talk"},{"host",2},{"text","Where I live, it is the rolling shutters on a bakery opening before dawn."},{"placement","after"}},
            QVariantMap{{"kind","talk"},{"host",3},{"text","I hear the gulls. They always start at the same hour."},{"placement","after"}}
        };
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{{"segments",segments},{"sources",QVariantList{}}}}});
        QTRY_VERIFY(item("showPart2"));
        QVERIFY(click("appendmusic"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QTRY_VERIFY(popup("podcastPicker"));
        QVERIFY(click("chooseRecording0"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("appendstation"));
        QTRY_VERIFY(popup("podcastTurn"));
        QVERIFY(click("turnWordsInput"));
        type("You are listening to Night Window Radio.");
        QVERIFY(click("turnPlacement"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Over outro"));
        QTRY_VERIFY(!window->findChild<QObject *>("options")->property("visible").toBool());
        QTRY_VERIFY(item("turnOffsetPlus"));
        QVERIFY(click("turnOffsetPlus"));
        capture("podcast-id");
        QVERIFY(click("podcastTurnAccept"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(item("showPart4"));
        capture("podcast-order");
        // A station ID belongs to the preceding track, even when more music is added.
        const QVariant extra=QVariantMap{{"tracks",QVariantList{2,3,4,5}}};
        QVERIFY(QMetaObject::invokeMethod(item("podcastPage"),"showOrder",Q_ARG(QVariant,extra)));
        auto expanded=item("podcastPage")->property("parts").value<QJSValue>().toVariant().toList();
        QCOMPARE(expanded.size(),9);
        QCOMPARE(expanded.last().toMap()["kind"].toString(),"station");
        QCOMPARE(expanded[7].toMap()["track"].toInt(),1);
        QVERIFY(click("undoShow"));
        QVERIFY(click("showMix"));
        QTRY_VERIFY(popup("podcastMix"));
        QVERIFY(click("voiceSeed"));
        type("0");
        QCOMPARE(item("voiceSeedMode")->property("value").toString(),"fixed");
        QVERIFY(click("podcastMixAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("renderEpisode"));
        call=last("local");
        request=call["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"render");
        QCOMPARE(request["project"].toMap().value("seed").toString(),"0");
        const auto parts=request["project"].toMap()["segments"].toList();
        QCOMPARE(parts.size(),5);
        QCOMPARE(parts.last().toMap()["kind"].toString(),"station");
        QCOMPARE(parts.last().toMap()["placement"].toString(),"outro");
        QCOMPARE(parts.last().toMap()["offsetMs"].toInt(),100);
        QCOMPARE(parts[3].toMap()["track"].toInt(),1);
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{{"master",1},{"playlist",7}}}});
        QTRY_VERIFY(!last("refresh").isEmpty());
        QVERIFY(click("podcastSources"));
        QTRY_VERIFY(popup("podcastSourcesDialog"));
        QVERIFY(click("sourceChoice"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QTRY_VERIFY(item("sourceLinksInput"));
        QVERIFY(click("sourceLinksInput"));
        type("https://www.nasa.gov/feed/");
        QVERIFY(click("fetchSources"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!window->findChild<QObject *>("confirm")->property("visible").toBool());
        call=last("local");
        request=call["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"sources");
        QVERIFY(request["allowNetwork"].toBool());
        const QVariantMap article{{"title","Inside the night sky"},{"url","https://www.nasa.gov/example/"},{"published","28 December 2026"},
            {"summary","An example article excerpt for a local test of how source review works."}};
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{{"sources",QVariantList{article}}}}});
        capture("podcast-sources");
        QVERIFY(click("podcastSourcesDialogAccept"));
        QTRY_VERIFY(!modal());
        window->resize(790,610);
        QTest::qWait(100);
        capture("podcast-compact");
    }

    void podcastPasteAndMusic() {
        const QVariantMap voice{{"id","kokoro"},{"name","Kokoro"},{"voices",QStringList{"af_heart","am_michael"}},{"ready",true}};
        status["podcast"]=QVariantMap{{"engines",QVariantList{voice}}};
        receive("status",status);
        QVERIFY(click("navPodcast"));
        page("podcast");
        QVERIFY(click("podcastHosts2"));
        QVERIFY(click("podcastScriptMode"));
        QVERIFY(click("podcastContentInput"));
        type("Host 1: Good morning.");
        QVERIFY(click("podcastPlaylist"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Morning"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("podcastGenerate"));
        const auto call=last("local");
        auto req=call["task"].toMap()["request"].toMap();
        QCOMPARE(req["action"].toString(),"script");
        QVERIFY(!req["allowNetwork"].toBool());
        QVERIFY(req["project"].toMap().value("direct").toBool());
        QCOMPARE(req["project"].toMap().value("musicList").toInt(),7);
        const QVariantList lines{QVariantMap{{"kind","talk"},{"host",1},{"text","Good morning."}},QVariantMap{{"kind","talk"},{"host",2},{"text","Hello."}}};
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{{"segments",lines}}}});
        QTRY_VERIFY(item("showPart3"));
        QVERIFY(click("renderEpisode"));
        req=last("local")["task"].toMap()["request"].toMap();
        QCOMPARE(req["action"].toString(),"render");
        const auto parts=req["project"].toMap()["segments"].toList();
        QCOMPARE(parts.size(),4);
        QCOMPARE(parts[1].toMap()["track"].toInt(),2);
        QCOMPARE(parts[2].toMap()["track"].toInt(),1);
    }


    void seedPolicyAndPromptFilters() {
        auto second=recipe;
        second["title"]="Empty station";
        second["model"]="turbo";
        second["genre"]="Ambient";
        second["lyrics"]="Tuesday moon";
        second["prompt"]="Bright pads";
        second["seed"]=0;
        second["same_seed"]=true;
        auto saved=tracks["presets"].toList();
        saved << QVariantMap{{"id",46},{"name","Slow burn"},{"recipe",second}};
        tracks["presets"]=saved;
        receive("library",tracks);
        control(Qt::Key_5);
        page("prompts");
        QTRY_VERIFY(item("savedPromptList"));
        auto *list=item("savedPromptList");
        QTRY_COMPARE(list->property("count").toInt(),2);
        control(Qt::Key_F);
        type("BRIGHT");
        QCOMPARE(list->property("count").toInt(),2);
        QVERIFY(click("presetGenre"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Ambient"));
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(list->property("count").toInt(),1);
        control(Qt::Key_K);
        type("slow tuesday");
        QTRY_COMPARE(list->property("count").toInt(),1);
        QVERIFY(click("presetModel"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Flash"));
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(list->property("count").toInt(),0);
        QVERIFY(click("presetModel"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("All models"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(item("usePrompt46"));
        capture("filtered-prompts");
        QVERIFY(click("usePrompt46"));
        page("studio");
        QTRY_COMPARE(item("studio")->property("seed").toString(),"0");
        QVERIFY(item("studio")->property("sameSeed").toBool());
        QVERIFY(click("details"));
        QTRY_VERIFY(popup("detailsDialog"));
        QCOMPARE(item("seedFieldMode")->property("value").toString(),"fixed");
        capture("fixed-seed");
        item("seedField")->setProperty("text","1,234");
        QTRY_VERIFY(!item("detailsDialogAccept")->isEnabled());
        item("seedField")->setProperty("text","2147483648");
        QTRY_VERIFY(!item("detailsDialogAccept")->isEnabled());
        item("seedField")->setProperty("text","2147483647");
        QTRY_VERIFY(item("detailsDialogAccept")->isEnabled());
        QVERIFY(click("seedFieldRoll"));
        const auto rolled=item("seedField")->property("text").toString();
        QVERIFY(!rolled.isEmpty());
        QVERIFY(click("seedFieldMode"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Sequence"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("detailsDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(item("studio")->property("seed").toString(),rolled);
        QVERIFY(!item("studio")->property("sameSeed").toBool());
        QVERIFY(click("details"));
        QTRY_VERIFY(popup("detailsDialog"));
        QCOMPARE(item("seedFieldMode")->property("value").toString(),"sequence");
        QVERIFY(click("seedFieldMode"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Random"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("detailsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(item("studio")->property("seed").toString().isEmpty());
        QVERIFY(click("countPlus"));
        QVERIFY(click("promptInput"));
        control(Qt::Key_Return);
        QTRY_COMPARE(last("generate").value("count").toInt(),2);
        auto r=last("generate").value("recipe").toMap();
        QVERIFY(r.value("seed").isNull());
        QVERIFY(!r.value("same_seed").toBool());
    }

    void appMemoryLimitAdvice() {
        const QString warning="App memory limit (768 MiB). 100 MiB left for rendering, 2048 MiB estimated for loading.";
        const QVariantMap job{{"id",382},{"recipe",recipe},{"state","failed"},{"stage","error"},
            {"error",warning},{"progress",0.0},{"number",1},{"total",1}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",true}});
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0Problem"));
        QVERIFY(item("job0Problem")->property("text").toString().startsWith("App memory limit"));
        QVERIFY(click("job0Problem"));
        QTRY_VERIFY(popup("error"));
        QCOMPARE(item("failureAdvice")->property("text").toString(),warning);
        QVERIFY(!item("failureFreeMemory"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
    }

    void failureAdviceAndModelControls() {
        const QString raw="Flash failed to load. RuntimeError: warmup failed, expected [(0, 768)], got model worker exited: 1 • torch.OutOfMemoryError: CUDA out of memory. Tried to allocate 24.00 MiB.";
        const QVariantMap job{{"id",381},{"recipe",recipe},{"state","failed"},{"stage","error"},{"error",raw},{"progress",0.0},{"number",1},{"total",1}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",true}});
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0Problem"));
        const auto user=item("job0Problem")->property("text").toString();
        QVERIFY(user.contains("Flash ran out of GPU memory"));
        QVERIFY(!user.contains("RuntimeError"));
        QVERIFY(click("job0Problem"));
        QTRY_VERIFY(popup("error"));
        auto sampleGpu=[&](int used,int free) {
            QVariantMap gpu{{"name","Test GPU"},{"used",used},{"total",8192}};
            if(free>=0)gpu["free"]=free;
            backend->receive({{"event","resources"},{"value",QVariantMap{{"gpu",gpu},{"workers",QVariantList{}}}}});
        };
        sampleGpu(7846,17); // The remaining 329 MiB are reserved by the driver.
        QTRY_VERIFY(item("failureFreeMemory"));
        QCOMPARE(item("failureFreeMemory")->property("text").toString(),"17 MiB free now");
        QVERIFY(item("failureAdvice")->property("text").toString().contains("retry"));
        QVERIFY(!item("failureRaw"));
        capture("gpu-error");
        QVERIFY(click("failureDetails"));
        QTRY_VERIFY(item("failureRaw"));
        QCOMPARE(item("failureRaw")->property("text").toString(),raw);
        QVERIFY(click("errorExtra"));
        QTRY_VERIFY(popup("modelControls"));
        sampleGpu(7863,0);
        QTRY_VERIFY(item("controlsFreeMemory"));
        QCOMPARE(item("controlsFreeMemory")->property("text").toString(),"0 MiB free now");
        sampleGpu(7846,-1);
        QCOMPARE(item("controlsFreeMemory")->property("text").toString(),"Unavailable");
        sampleGpu(156,7707);
        QCOMPARE(item("controlsFreeMemory")->property("text").toString(),"7.53 GiB free now");
        QVERIFY(click("startModel"));
        QCOMPARE(last("runModel").value("model").toString(),"flash");
        QCOMPARE(last("runModel").value("operation").toString(),"start");
        backend->receive({{"event","modelState"},{"model","flash"},{"state","ready"},{"seconds",115}});
        QTRY_VERIFY(item("restartModel")->isEnabled());
        sampleGpu(3418,4445);
        capture("model-controls");
        QVERIFY(click("restartModel"));
        QCOMPARE(last("runModel").value("operation").toString(),"restart");
        QVERIFY(click("stopModel"));
        QCOMPARE(last("runModel").value("operation").toString(),"stop");
        backend->receive({{"event","modelState"},{"model",""},{"state","idle"}});
        QTRY_VERIFY(!item("stopModel")->isEnabled());
        sampleGpu(156,7707);
        QVERIFY(click("modelControlsAccept"));
        QTRY_VERIFY(!window->findChild<QObject *>("modelControls")->property("visible").toBool());
        QTRY_COMPARE(item("failureFreeMemory")->property("text").toString(),"7.53 GiB free now");
        QVERIFY(click("errorAccept"));
        QTRY_COMPARE(last("retry").value("id").toInt(),381);
        QTRY_VERIFY(!modal());
        QVERIFY(click("queueCleanup"));
        QTRY_VERIFY(popup("cleanup"));
        QVERIFY(!item("cleanupAccept")->isEnabled());
        QVERIFY(!item("clear-waiting")->isEnabled());
        QVERIFY(click("showErrors"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QTRY_VERIFY(popup("error"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!window->findChild<QObject *>("error")->property("visible").toBool());
        QVERIFY(click("clear-errors"));
        QVERIFY(click("clear-jobs"));
        capture("queue-cleanup");
        QVERIFY(click("cleanupAccept"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("cleanup").isEmpty());
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(last("cleanup").value("targets").toStringList(),QStringList({"errors","jobs"}));
    }

    void mediaTypeFilterAndEdit() {
        auto songs=tracks["tracks"].toList();
        for(int i=0;i<3;i++){
            auto song=songs[i].toMap();
            auto meta=song["meta"].toMap();
            meta["kind"]=i==2?"show":"speech";
            song["meta"]=meta;
            songs[i]=song;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
        QVERIFY(click("navMedia"));
        page("media");
        QTRY_VERIFY(item("mediaManager"));
        for(const auto &type:QStringList{"Music","Shows","Speech"}){
            QVERIFY(click("mediaKind"));
            QTRY_VERIFY(popup("options"));
            QVERIFY(clickOption(type));
            QTRY_VERIFY(!modal());
            const int count=type=="Music"?3:type=="Shows"?1:2;
            QTRY_VERIFY(item("mediaRow"+QString::number(count-1)));
            QTRY_VERIFY(!item("mediaRow"+QString::number(count)));
        }
        QVERIFY(click("mediaCheck0"));
        QVERIFY(click("mediaCheck1"));
        QVERIFY(click("mediaExtras"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Set media type"));
        QTRY_VERIFY(item("menuBack"));
        QVERIFY(clickOption("Music"));
        QTRY_COMPARE(last("edit").value("fields").toMap().value("kind").toString(),"music");
        QCOMPARE(last("edit").value("ids").toList(),QVariantList({1,2}));
    }

    void firstRunTour() {
        QVERIFY(!popup("welcomeTour"));
        backend->receive({{"event","draft"},{"value",QVariantMap{{"volume",0.0}}},{"tour",1}});
        QTRY_VERIFY(popup("welcomeTour"));
        auto *guide=window->findChild<QObject *>("welcomeTour");
        QVERIFY(guide);
        QCOMPARE(guide->property("step").toInt(),1);
        QVERIFY(click("tourCard0"));
        QTRY_VERIFY(popup("settingsDialog"));
        auto *settings=window->findChild<QObject *>("settingsDialog");
        QCOMPARE(settings->property("pane").toInt(),1);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(click("tourCard1"));
        QTRY_VERIFY(popup("settingsDialog"));
        QCOMPARE(settings->property("pane").toInt(),3);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(click("tourNext"));
        QTRY_COMPARE(last("tour")["step"].toInt(),2);
        QVERIFY(click("tourCard0"));
        auto *studio=item("studio");
        QVERIFY(studio);
        const auto draft=studio->property("prompt").toString();
        QVERIFY(!draft.isEmpty());
        QVERIFY(last("generate").isEmpty());
        QTest::keyClick(window,Qt::Key_Right);
        QTRY_COMPARE(guide->property("step").toInt(),3);
        QVERIFY(click("tourBack"));
        QTRY_COMPARE(guide->property("step").toInt(),2);
        // The saved IDs predate the new Podcast chapter in third position.
        const QList<int> chapters{1,2,7,3,4,5,6};
        for(int i=3;i<=chapters.size();++i) {
            QVERIFY(click("tourStep"+QString::number(i)));
            QTRY_COMPARE(last("tour")["step"].toInt(),chapters.at(i-1));
            QVERIFY(item("tourTitle"));
            QVERIFY(!item("tourTitle")->property("truncated").toBool());
        }
        QVERIFY(click("tourNext"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),0);
        QCOMPARE(last("tour")["step"].toInt(),0);
        QVERIFY(click("navSettings"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("replayTour"));
        QTRY_VERIFY(popup("welcomeTour"));
        QVERIFY(click("tourStep2"));
        QVERIFY(!item("tourCard0")->isEnabled());
        QCOMPARE(studio->property("prompt").toString(),draft);
        QCOMPARE(last("tour")["step"].toInt(),0);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),0);
        backend->receive({{"event","draft"},{"tour",4}});
        QTRY_VERIFY(popup("welcomeTour"));
        QCOMPARE(guide->property("step").toInt(),5);
        QCOMPARE(item("tourTitle")->property("text").toString(),"Listen your way");
        QVERIFY(click("skipTour"));
        QTRY_COMPARE(last("tour")["step"].toInt(),0);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),0);
        QTest::keyClick(window,Qt::Key_F1,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("welcomeTour"));
        QVERIFY(click("skipTour"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),0);
    }

    void podcastSetupTour() {
        window->resize(1280,864);
        const QVariantMap writer{{"id","gemma-4-e4b"},{"name","Gemma 4 E4B"},{"provider","Google"},
            {"contexts",QVariantList{8192,16384,32768}},{"bytes",5154941280LL},{"ready",true},
            {"url","https://huggingface.co/google/gemma-4-E4B-it-qat-q4_0-gguf"},{"license","Apache 2.0"}};
        const QVariantMap voice{{"id","kokoro"},{"name","Kokoro"},{"voices",QStringList{"af_heart","am_michael","bf_emma"}},
            {"ready",false},{"bytes",353746785}};
        status["podcast"]=QVariantMap{{"engines",QVariantList{voice}},{"writers",QVariantMap{{"managed",true},{"omarchy",true}}},
                                       {"localWriters",QVariantList{writer}}};
        status["models"]=QVariantList{};
        receive("status",status);
        receive("library",QVariantMap{{"tracks",QVariantList{}},{"playlists",QVariantList{}},{"presets",QVariantList{}}});
        const QVariantMap episode{{"topic","A late night radio show"}};
        backend->receive({{"event","draft"},{"value",QVariantMap{{"volume",0.0}}},{"tour",1},{"podcast",episode}});
        QTRY_VERIFY(popup("welcomeTour"));
        capture("welcome");
        QVERIFY(click("tourStep3"));
        QTRY_COMPARE(last("tour")["step"].toInt(),7);
        QCOMPARE(item("tourTitle")->property("text").toString(),"Create a podcast");
        capture("welcome-podcast");
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("tourCard0"));
        QTRY_VERIFY(popup("podcastWriterDialog"));
        const auto list=last("local");
        const auto request=list["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"textModel");
        QCOMPARE(request["operation"].toString(),"list");
        const QVariantMap inkling{{"id","inkling"},{"name","Inkling 2 Mini"},{"state","inactive"}};
        backend->receive({{"event","localResult"},{"token",list["token"]},{"value",QVariantMap{{"models",QVariantList{inkling}}}}});
        QTRY_VERIFY(item("writerContext32768"));
        QVERIFY(click("omarchyTextModel"));
        QTRY_VERIFY(popup("options"));
        auto *options=window->findChild<QObject *>("options");
        const auto choices=options->property("choices").value<QJSValue>();
        QCOMPARE(choices.property("length").toInt(),2);
        QCOMPARE(choices.property(0).property("label").toString(),"Gemma 4 E4B");
        QCOMPARE(choices.property(1).property("label").toString(),"Inkling 2 Mini");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!options->property("visible").toBool());
        QVERIFY(click("writerContext32768"));
        QVERIFY(click("podcastWriterDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTRY_COMPARE(last("podcastDraft")["value"].toMap()["writerContext"].toInt(),32768);
        QCOMPARE(last("podcastDraft")["value"].toMap()["model"].toString(),"gemma-4-e4b");
        QCOMPARE(last("podcastDraft")["value"].toMap()["topic"],episode["topic"]);
        QCOMPARE(window->findChild<QObject *>("welcomeTour")->property("contextName").toString(),"32K");
        QVERIFY(click("tourCard1"));
        QTRY_VERIFY(popup("speechEngines"));
        QVERIFY(item("setupVoice0"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(popup("welcomeTour"));
        window->resize(875,620);
        capture("welcome-podcast-compact");
        QVERIFY(click("tourCard2"));
        QTRY_VERIFY(!modal());
        page("podcast");
        QTRY_COMPARE(last("tour")["step"].toInt(),0);
        QCOMPARE(item("podcastWriter")->property("text").toString(),"Gemma 4 E4B");
        QCOMPARE(last("local")["token"],list["token"]);
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(last("generate").isEmpty());
    }

    void localizedPodcastTour() {
        window->resize(970,720);
        connect(translator.get(), &Translator::changed, engine.get(), &QQmlEngine::retranslate);
        backend->receive({{"event","draft"},{"tour",7}});
        QTRY_VERIFY(popup("welcomeTour"));
        auto *guide=window->findChild<QObject *>("welcomeTour");
        QCOMPARE(guide->property("step").toInt(),3);
        QFile language(temp.filePath("language"));
        for (const QString &code:QStringList{"da","ar","en"}) {
            QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
            language.write(code.toLatin1());
            language.close();
            QTRY_COMPARE(translator->language(),code);
            QTRY_VERIFY(item("tourTitle"));
            QTRY_COMPARE(item("tourTitle")->property("text").toString(),
                         QCoreApplication::translate("WelcomeTour","Create a podcast"));
            QVERIFY(!item("tourTitle")->property("truncated").toBool());
            QCOMPARE(translator->rtl(),code=="ar");
            capture("welcome-podcast-"+code);
        }
        QVERIFY(language.remove());
        QVERIFY(click("skipTour"));
        QTRY_VERIFY(!modal());
        QVERIFY(last("local").isEmpty());
    }

    void findAndOpenContributorLinks() {
        window->resize(970,720);
        receive("updates",QVariantMap{{"version","0.14.0"},{"phase","current"},{"managed",true},{"automatic",true}});
        QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("commandPalette"));
        type("contributors");
        QTRY_COMPARE(item("commands")->property("count").toInt(),1);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(popup("settingsDialog"));
        auto *name=item("contributorName-i-am-logger");
        auto *profile=item("contributorProfile-i-am-logger");
        QVERIFY(name && profile);
        QCOMPARE(name->property("heading").toString(),"Contributors");
        QCOMPARE(name->property("name").toString(),"Logger");
        QCOMPARE(profile->property("text").toString(),"@i-am-logger");
        capture("contributors");
        window->resize(740,580);
        QTRY_VERIFY(name->width()>=name->implicitWidth());
        capture("about-small");

        // Intercept the real desktop actions without launching a browser.
        QSignalSpy links(this,&StudioTests::creditLinkOpened);
        QDesktopServices::setUrlHandler("https",this,"creditLinkOpened");
        const auto reset=qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        profile->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(links.size(),1);
        QCOMPARE(links.takeFirst().at(0).toUrl(),QUrl("https://github.com/i-am-logger"));
        for(int pull:{1,2}){
            QVERIFY(click(QString("contributorPull-i-am-logger-%1").arg(pull)));
            QTRY_COMPARE(links.size(),1);
            QCOMPARE(links.takeFirst().at(0).toUrl(),QUrl(QString("https://github.com/marcho78/gen-tracks/pull/%1").arg(pull)));
        }

        connect(translator.get(), &Translator::changed, engine.get(), &QQmlEngine::retranslate);
        QFile language(temp.filePath("language"));
        for (const auto &code:QStringList{"da","ar","en"}) {
            QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
            language.write(code.toLatin1());
            language.close();
            QTRY_COMPARE(translator->language(),code);
            QTRY_COMPARE(name->property("heading").toString(),QCoreApplication::translate("AboutPanel","Contributors"));
            QVERIFY(profile->width()>=profile->implicitWidth());
            capture("contributors-"+code);
        }
        QVERIFY(language.remove());
    }

    void helpAndUpdates() {
        QTest::keyClick(window,Qt::Key_F1);
        QTRY_VERIFY(popup("help"));
        auto *results=item("helpResults");
        QVERIFY(results);
        QTRY_VERIFY(results->property("count").toInt()>=18);
        for (const auto &query : {"podcast tour", "gemma", "neutrino", "kokoro"}) {
            type(query);
            QTRY_COMPARE(results->property("count").toInt(),1);
            auto entries=window->findChild<QObject *>("help")->property("matches").value<QJSValue>();
            QCOMPARE(entries.property(0).property("binding").toString(),"Ctrl+Shift+F1");
            QTest::keyClick(window,Qt::Key_Escape);
        }
        type("beta channel");
        QTRY_COMPARE(results->property("count").toInt(),1);
        auto updates=window->findChild<QObject *>("help")->property("matches").value<QJSValue>();
        QCOMPARE(updates.property(0).property("label").toString(),"Update channel");
        QTest::keyClick(window,Qt::Key_Escape);
        type("title writer");
        QTRY_COMPARE(results->property("count").toInt(),1);
        auto naming=window->findChild<QObject *>("help")->property("matches").value<QJSValue>();
        QCOMPARE(naming.property(0).property("label").toString(),"Name your tracks");
        QTest::keyClick(window,Qt::Key_Escape);
        type("podcast locally");
        QTRY_COMPARE(results->property("count").toInt(),1);
        auto articles=window->findChild<QObject *>("help")->property("matches").value<QJSValue>();
        QCOMPARE(articles.property(0).property("binding").toString(),"Ctrl+0");
        QTest::keyClick(window,Qt::Key_Escape);
        type("icecast");
        QTRY_COMPARE(results->property("count").toInt(),2);
        articles=window->findChild<QObject *>("help")->property("matches").value<QJSValue>();
        QCOMPARE(articles.property(0).property("label").toString(),"Broadcast");
        QCOMPARE(articles.property(1).property("label").toString(),"Stream an MP4");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(results->property("count").toInt()>=18);
        QVERIFY(click("helpKeys"));
        QTRY_VERIFY(results->property("count").toInt()>=80);
        for(const auto &key:{"alt+1","alt+6","ctrl+shift+h","ctrl+shift+x"}){
            type(key);
            QTRY_COMPARE(results->property("count").toInt(),1);
            QTest::keyClick(window,Qt::Key_Escape);
        }
        type("equalizer");
        QTRY_COMPARE(results->property("count").toInt(),4);
        QTest::keyClick(window,Qt::Key_Escape);
        type("mini seek");
        QTRY_COMPARE(results->property("count").toInt(),1);
        QTest::keyClick(window,Qt::Key_Escape);
        type("party volume");
        QTRY_COMPARE(results->property("count").toInt(),1);
        QTest::keyClick(window,Qt::Key_Escape);
        type("ctrl+left");
        QTRY_COMPARE(results->property("count").toInt(),4);
        QTest::keyClick(window,Qt::Key_Down);
        QTest::keyClick(window,Qt::Key_Down);
        QTRY_COMPARE(results->property("currentIndex").toInt(),1);
        QVariantMap state{{"version","0.12.0"},{"build",1},{"phase","current"},{"managed",true},{"automatic",true}};
        receive("updates",state);
        QVERIFY(click("helpAbout"));
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("aboutPanel"));
        QCOMPARE(item("aboutWebsite")->property("hint").toString(),"https://devsecai.sh");
        QCOMPARE(item("aboutX")->property("hint").toString(),"https://x.com/devsec_ai");
        QCOMPARE(item("appVersion")->property("text").toString(),"v0.12.0");
        capture("about");
        QVERIFY(click("automaticUpdates"));
        QTRY_COMPARE(last("updates")["request"].toString(),"disable");
        state["automatic"]=false;
        receive("updates",state);
        QVERIFY(click("checkUpdates"));
        QTRY_COMPARE(last("updates")["request"].toString(),"check");
        state["phase"]="available";
        state["latest"]="v0.12.0-build.2";
        receive("updates",state);
        QVERIFY(click("checkUpdates"));
        QTRY_COMPARE(last("updates")["request"].toString(),"download");
        state["phase"]="ready";
        receive("updates",state);
        QVERIFY(item("updateStatus")->property("text").toString().contains("v0.12.0"));
        QVERIFY(item("updateStatus")->property("text").toString().contains("Build 2"));
        QVERIFY(item("restartUpdate"));
        QVERIFY(click("discardUpdate"));
        QTRY_COMPARE(last("updates")["request"].toString(),"discard");
        state["phase"]="error";
        state["reason"]="invalid";
        receive("updates",state);
        QVERIFY(item("updateStatus")->property("text").toString().contains("Verification"));
        QVERIFY(click("settingsDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(popup("help"));
    }

    void updateChannels(){
        QVariantMap state{{"version","0.15.0"},{"build",41},{"phase","current"},{"managed",true},
                          {"automatic",true},{"channel","stable"},{"installedChannel","stable"},
                          {"installedTag","v0.15.0-build.41"}};
        const QString beta="v0.15.1-beta.42+g1a2b3c4";
        receive("updates",state);
        QVERIFY(click("navSettings"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("settingsPane4"));
        QTRY_VERIFY(item("updateChannel-beta")&&item("updateChannel-stable"));
        QVERIFY(item("updateChannel-stable")->property("active").toBool());
        capture("stable-channel");
        QVERIFY(click("updateChannel-stable"));
        QVERIFY(!popup("confirm")&&last("updates").isEmpty());
        QVERIFY(click("updateChannel-beta"));
        QTRY_VERIFY(popup("confirm"));
        capture("beta-confirm");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(last("updates").isEmpty());
        QVERIFY(item("updateChannel-stable")->property("active").toBool());
        QVERIFY(click("updateChannel-beta"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        const auto requested=[&](){
            return last("updates")["request"].toMap()["channel"].toMap()["name"].toString();
        };
        QTRY_COMPARE(requested(),"beta");
        QVERIFY(!item("updateChannel-beta")->isEnabled());
        state["channel"]="beta";
        state["phase"]="idle";
        receive("updates",state);
        QTRY_COMPARE(last("updates")["request"].toString(),"download");
        QVERIFY(!item("automaticUpdates")->isEnabled());
        state["phase"]="current";
        receive("updates",state);
        QVERIFY(item("updateChannel-beta")->property("active").toBool());
        QCOMPARE(item("appVersion")->property("text").toString(),"v0.15.0");
        QVERIFY(item("updateStatus")->property("text").toString().contains("No newer beta"));
        state["phase"]="ready";
        state["latest"]=beta;
        receive("updates",state);
        QVERIFY(item("updateStatus")->property("text").toString().contains(beta));
        // A fast reply can arrive while the first confirmation still covers Settings.
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        capture("beta-ready");
        QVERIFY(click("updateChannel-stable"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(window->findChild<QObject *>("confirm")->property("message").toString().contains("discard"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(item("restartUpdate")&&item("navUpdate"));
        state.remove("latest");
        state["phase"]="current";
        state["installedChannel"]="beta";
        state["installedTag"]=beta;
        state["version"]="0.15.1";
        state["build"]=42;
        state["automatic"]=false;
        receive("updates",state);
        QCOMPARE(item("appVersion")->property("text").toString(),beta);
        capture("beta-installed");
        QVERIFY(item("copyInstalledVersion"));
        if(QGuiApplication::platformName()=="offscreen"){
            QVERIFY(click("copyInstalledVersion"));
            QCOMPARE(QGuiApplication::clipboard()->text(),beta);
            QCOMPARE(item("copyInstalledVersion")->property("symbol").toString(),"check");
        }
        QVERIFY(click("updateChannel-stable"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QTRY_COMPARE(requested(),"stable");
        state["channel"]="stable";
        state["phase"]="idle";
        receive("updates",state);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(requested(),"stable");
        QVERIFY(item("checkUpdates")->isEnabled()&&!item("automaticUpdates")->property("on").toBool());
        QVERIFY(item("updateChannelHint")->property("text").toString().contains("newer Stable"));
        capture("stable-wait");
        state["phase"]="unsupported";
        state["managed"]=false;
        receive("updates",state);
        QVERIFY(!item("updateChannel-beta")&&!item("updateChannel-stable"));
        QVERIFY(item("viewReleases"));
    }

    void updateNoticeAndRestart(){
        QVariantMap state{{"version","0.15.0"},{"build",10},{"phase","current"},{"managed",true},{"automatic",true},
                          {"installedChannel","stable"},{"installedTag","v0.15.0-build.10"}};
        receive("updates",state);
        QVERIFY(!item("navUpdate"));
        state["phase"]="available";
        state["latest"]="v0.15.0-build.11";
        receive("updates",state);
        QTRY_VERIFY(item("navUpdate")&&item("noticeAction"));
        QCOMPARE(item("navUpdate")->property("text").toString(),"Update available");
        capture("update-available");
        QVERIFY(click("noticeAction"));
        QTRY_VERIFY(popup("settingsDialog")&&item("appUpdates"));
        QCOMPARE(item("checkUpdates")->property("text").toString(),"Download update");
        QVERIFY(!item("restartUpdate"));
        capture("download-update");
        QVERIFY(click("checkUpdates"));
        QTRY_COMPARE(last("updates")["request"].toString(),"download");
        QVERIFY(!item("checkUpdates")->isEnabled());
        state["phase"]="ready";
        receive("updates",state);
        QVERIFY(item("restartUpdate")&&item("restartUpdate")->isEnabled());
        // Once prepared, closing About must leave a clear way back to the
        // verified build, even when discovery happened behind a modal.
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(!item("noticeAction"));
        QCOMPARE(item("navUpdate")->property("text").toString(),"Update ready");
        capture("update-ready");
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(item("restartUpdate")&&item("restartUpdate")->isEnabled());
        capture("restart-update");
        QVERIFY(click("restartUpdate"));
        QTRY_VERIFY(popup("confirm"));
        capture("restart-confirm");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(window->isVisible()&&last("updates")["request"]=="download");
        // Active tasks can start after the confirmation opens.
        QVERIFY(click("restartUpdate"));
        QTRY_VERIFY(popup("confirm"));
        backend->receive({{"event","mediaStarted"}});
        QVERIFY(click("confirmAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(!item("restartUpdate")->isEnabled());
        QVERIFY(window->isVisible()&&last("updates")["request"]=="download");
        backend->receive({{"event","mediaFinished"}});
        QTRY_VERIFY(item("restartUpdate")->isEnabled());
        // A host without a restart permit cannot shut the app down.
        QVERIFY(click("restartUpdate"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QTRY_COMPARE(last("updates")["request"].toString(),"status");
        receive("updates",state);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(window->isVisible()&&!window->property("allowExit").toBool());
        QVERIFY(item("updateRestartHint")->property("text").toString().contains("other Gen Tracks"));
        QVERIFY(click("settingsPane0"));
        QVERIFY(click("notifications"));
        QVERIFY(click("settingsPane4"));
        QVERIFY(!item("restartUpdate")->isEnabled());
        QVERIFY(item("updateRestartHint")->property("text").toString().contains("settings"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("discardUpdate"));
        QCOMPARE(last("updates")["request"].toString(),"discard");
        state["phase"]="idle";
        state.remove("latest");
        receive("updates",state);
        QVERIFY(!item("navUpdate")&&!item("restartUpdate"));
        state["phase"]="unsupported";
        state["managed"]=false;
        state["automatic"]=false;
        receive("updates",state);
        QVERIFY(!item("navUpdate")&&!item("automaticUpdates")&&!item("checkUpdates"));
        QVERIFY(item("viewReleases"));
        QSignalSpy links(this,&StudioTests::creditLinkOpened);
        QDesktopServices::setUrlHandler("https",this,"creditLinkOpened");
        const auto reset=qScopeGuard([]{ QDesktopServices::unsetUrlHandler("https"); });
        QVERIFY(click("viewReleases"));
        QTRY_COMPARE(links.size(),1);
        QCOMPARE(links.takeFirst().at(0).toUrl(),QUrl("https://github.com/marcho78/gen-tracks/releases"));
    }

    void updateDownloadProgress(){
        QVariantMap state{{"version","0.15.0"},{"build",10},{"phase","idle"},{"managed",true},{"automatic",true}};
        receive("updates",state);
        backend->receive({{"event","checkingUpdates"}});
        QVERIFY(!item("navUpdate"));
        backend->receive({{"event","updateDownload"},{"latest","v0.15.0-build.11"},{"percent",0}});
        QTRY_VERIFY(item("navUpdate"));
        QVERIFY(!item("noticeAction"));
        QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("commandPalette"));
        type("software updates");
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(popup("settingsDialog")&&item("appUpdates"));
        QVERIFY(item("updateProgress")&&!item("restartUpdate")&&!item("checkUpdates"));
        QVERIFY(!item("automaticUpdates")->isEnabled());
        backend->receive({{"event","updateDownload"},{"latest","v0.15.0-build.11"},{"percent",64}});
        QTRY_COMPARE(item("updateProgress")->property("text").toString(),"Downloading 64%");
        capture("update-progress");
        state["latest"]="v0.15.0-build.11";
        state["phase"]="error";
        state["reason"]="network";
        receive("updates",state);
        QVERIFY(!item("updateProgress")&&!item("restartUpdate"));
        QVERIFY(item("updateStatus")->property("text").toString().contains("connection"));
        QCOMPARE(item("checkUpdates")->property("text").toString(),"Download update");
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("checkUpdates"));
        QTRY_COMPARE(last("updates")["request"].toString(),"download");
        state["phase"]="ready";
        state.remove("reason");
        receive("updates",state);
        QVERIFY(item("restartUpdate")&&item("restartUpdate")->isEnabled());
    }

    void updateNoticeCompact(){
        QVariantMap state{{"version","0.15.0"},{"build",10},{"phase","ready"},{"managed",true},
                          {"automatic",true},{"latest","v0.15.0-build.11"}};
        window->resize(600,440);
        receive("draft",QVariantMap{{"layout","compact"},{"zoom",120}});
        receive("updates",state);
        QTRY_VERIFY(item("noticeClose"));
        QVERIFY(click("noticeClose"));
        QTRY_VERIFY(!item("noticeClose"));
        // The compact action remains clickable without a transient toast.
        QVERIFY(item("navUpdate")&&item("navSettings")&&item("playlist0"));
        auto rect=[&](const QString &name){
            auto *row=item(name);
            return row->mapRectToScene(row->boundingRect());
        };
        capture("update-small");
        QTRY_VERIFY(rect("navUpdate").bottom()<=rect("navSettings").top());
        QVERIFY(rect("navSettings").bottom()<=rect("player").top());
        QVERIFY2(rect("playlist0").bottom()<=rect("navUpdate").top(),
            qPrintable(QString("%1 > %2").arg(rect("playlist0").bottom()).arg(rect("navUpdate").top())));
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(item("restartUpdate"));
        const auto button=rect("restartUpdate");
        QVERIFY(button.top()>0&&button.bottom()<=rect("settingsDialogAccept").top());
        QVERIFY(item("updateChannel-beta")&&item("updateChannel-stable"));
        QVERIFY(rect("updateChannel-beta").top()>0);
        QVERIFY(rect("updateChannel-beta").bottom()<=rect("settingsDialogAccept").top());
        capture("update-small-about");
        QVERIFY(click("restartUpdate"));
        QTRY_VERIFY(popup("confirm"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("play"));
        QTRY_VERIFY(playing());
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(!item("restartUpdate")->isEnabled());
        QVERIFY(item("updateRestartHint")->property("text").toString().contains("playback"));
        QVERIFY(playing());
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("play"));
        QTRY_VERIFY(!playing());
        window->resize(1290,850);
        receive("draft",QVariantMap{{"layout","classic"},{"zoom",100}});
        connect(translator.get(),&Translator::changed,engine.get(),&QQmlEngine::retranslate);
        QFile language(temp.filePath("language"));
        for(const auto &code:QStringList{"da","ar","en"}){
            QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
            language.write(code.toLatin1());language.close();
            QTRY_COMPARE(translator->language(),code);
            QTRY_COMPARE(item("navUpdate")->property("text").toString(),QCoreApplication::translate("Main","Update ready"));
            capture("update-"+code);
            QVERIFY(click("navUpdate"));
            QTRY_VERIFY(popup("settingsDialog"));
            QVERIFY(item("restartUpdate")->isEnabled());
            QVERIFY(item("updateChannel-stable")->property("active").toBool());
            capture("updates-about-"+code);
            QVERIFY(click("settingsDialogAccept"));
            QTRY_VERIFY(!modal());
        }
        QVERIFY(language.remove());
    }

    void generateCover() {
        artworkModels();
        QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("coverDialog"));
        QCOMPARE(last("coverInfo")["title"].toString(),"Night lights");
        QCOMPARE(last("coverInfo")["music"].toString(),"Bright arpeggios");
        QCOMPARE(last("coverInfo")["genre"].toString(),"Electronic");
        coverInfo();
        QVERIFY(item("coverModelflux")->property("active").toBool());
        QVERIFY(!item("coverDialogAccept")->isEnabled());
        capture("artwork");
        QVERIFY(click("coverGenerate"));
        const auto task=last("local")["task"].toMap();
        QCOMPARE(task["kind"].toString(),"cover");
        const auto first=task["request"].toMap();
        QCOMPARE(first["model"].toString(),"flux");
        QVERIFY(first["seed"].isNull());
        QCOMPARE(item("coverSeedMode")->property("value").toString(),"random");
        QVERIFY(first["prompt"].toString().startsWith("A lone figure"));
        QVERIFY(!item("coverModelqwen-image")->isEnabled());
        const auto canceled=last("local")["token"];
        backend->receive({{"event","localProgress"},{"token",canceled},{"stage","artDrawing"},{"progress",0.5}});
        QVERIFY(click("coverStop"));
        QCOMPARE(last("stopLocal")["token"],canceled);
        QVERIFY(click("coverModelqwen-image"));
        QVERIFY(click("coverSeed"));
        type("978");
        QVERIFY(click("coverGenerate"));
        const auto second=last("local")["task"].toMap()["request"].toMap();
        QCOMPARE(second["model"].toString(),"qwen-image");
        QCOMPARE(second["seed"].toInt(),978);
        QCOMPARE(item("coverSeedMode")->property("value").toString(),"fixed");
        backend->receive({{"event","localResult"},{"token",canceled},{"value",sampleCover()}});
        QVERIFY(!item("coverDialogAccept")->isEnabled());
        finishCover("qwen-image");
        QVERIFY(last("edit").isEmpty());
        QVERIFY(click("coverReuse"));
        QCOMPARE(item("coverSeed")->property("text").toString(),"7442");
        QCOMPARE(item("coverPrompt")->property("text").toString(),"Morning fog");
        QVERIFY(click("coverModelflux"));
        QVERIFY(click("coverGenerate"));
        finishCover();
        QVERIFY(click("coverPrevious"));
        QCOMPARE(item("coverPreview")->property("custom").toString(),"2222222222222222");
        QVERIFY(click("coverPrevious"));
        QVERIFY(!item("coverDialogAccept")->isEnabled());
        QVERIFY(click("coverNext"));
        QVERIFY(click("coverDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(last("edit")["id"].toInt(),1);
        QCOMPARE(last("edit")["fields"].toMap()["artwork"].toString(),"2222222222222222");
        QVERIFY(last("coverPreferences").isEmpty());
    }
    void coverSetupAndSettings() {
        artworkModels(false);
        QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("coverDialog"));
        coverInfo();
        QVERIFY(click("coverGenerate"));
        QTRY_VERIFY(popup("modelInstallDialog"));
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(last("local").isEmpty());
        capture("artworkInstall");
        QVERIFY(click("modelInstallDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(last("installModel")["model"].toString(),"flux");
        backend->receive({{"event","modelSetup"},{"model","flux"},
             {"value",QVariantMap{{"stage","weights"},{"received",2050000000LL},{"total",5293871164LL}}}});
        QTRY_VERIFY(item("coverStop"));
        artworkModels();
        backend->receive({{"event","modelSetupFinished"},{"model","flux"}});
        QTRY_VERIFY(item("coverGenerate"));
        QCOMPARE(item("studio")->property("modelId").toString(),"flash");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("artworkModels"));
        QTRY_VERIFY(item("useqwen-image"));
        capture("artworkSettings");
        QVERIFY(click("useqwen-image"));
        auto preferences=last("coverPreferences")["preferences"].toMap();
        QCOMPARE(preferences["model"].toString(),"qwen-image");
        QVERIFY(!preferences["automatic"].toBool());
        artworkModels(true,"qwen-image");
        QVERIFY(click("automaticArtwork"));
        QVERIFY(last("coverPreferences")["preferences"].toMap()["automatic"].toBool());
        artworkModels(true,"qwen-image",true);
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("coverDialog"));
        coverInfo(sampleCover());
        QVERIFY(item("coverModelqwen-image")->property("active").toBool());
        QCOMPARE(item("coverPrompt")->property("text").toString(),"Morning fog");
        QVERIFY(click("coverGenerate"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(last("stopLocal")["token"],last("local")["token"]);
        QVERIFY(last("edit").isEmpty());
    }
    void coverQueue() {
        artworkModels();
        QVariantMap art{{"model","flux"},{"track",2},{"stage","artDrawing"},{"progress",0.52},{"count",2}};
        receive("queue",QVariantMap{{"jobs",QVariantList{}},{"paused",false},{"cover",art}});
        control(Qt::Key_3);
        page("queue");
        QTRY_VERIFY(item("queuedCovers"));
        capture("artworkQueue");
        QVERIFY(click("skipCover"));
        QCOMPARE(last("cancelCovers")["track"].toInt(),2);
        QVERIFY(click("queuePause"));
        QVERIFY(last("pause")["paused"].toBool());
        receive("queue",QVariantMap{{"jobs",QVariantList{}},{"paused",false}});
        QTRY_VERIFY(!item("queuedCovers"));
    }
    void stageCover_data() {
        QTest::addColumn<QString>("target");
        QTest::newRow("track") << QString("edit");
        QTest::newRow("album") << QString("album");
        QTest::newRow("bulk") << QString("bulk");
    }
    void stageCover() {
        QFETCH(QString,target);
        artworkModels();
        control(Qt::Key_2);
        page("all");
        const bool album=target=="album";
        const auto form=album?"albumDialog":target=="edit"?"editor":"mediaEditor";
        if(target!="edit")control(Qt::Key_A);
        if(album)QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier|Qt::ShiftModifier);
        else QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(popup(form));
        if(target!="bulk")type("new title");
        QVERIFY(click(target+"GenerateCover"));
        QTRY_VERIFY(popup("coverDialog"));
        if(target!="bulk")QCOMPARE(last("coverInfo")["title"].toString(),"new title");
        coverInfo();
        QTest::keyClick(window,Qt::Key_Return,Qt::ControlModifier);
        QTRY_COMPARE(last("local")["task"].toMap()["kind"].toString(),"cover");
        finishCover();
        QVERIFY(click("coverDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(last("edit").isEmpty());
        QVERIFY(click(QString(form)+"Accept"));
        const auto change=last("edit");
        const auto fields=change["fields"].toMap();
        QCOMPARE(fields["artwork"].toString(),"1111111111111111");
        if(target!="edit")QCOMPARE(change["ids"].toList().size(),6);
        if(target!="bulk")QCOMPARE(fields[album?"album":"title"].toString(),"new title");
    }

    void applyCoverToSelection() {
        artworkModels();
        control(Qt::Key_2);
        page("all");
        control(Qt::Key_A);
        QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("coverDialog"));
        coverInfo();
        QVERIFY(click("coverGenerate"));
        finishCover();
        QVERIFY(click("coverDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(last("edit")["ids"].toList().size(),6);
        QCOMPARE(last("edit")["fields"].toMap()["artwork"].toString(),"1111111111111111");
    }

    void firstLocalModel() {
        QVariantMap row{{"id","minimax"},{"name","MiniMax Music 3"},{"ready",false},
                        {"enabled",false},{"min",10},{"max",300},{"downloadBytes",8627184576LL}};
        status["models"]=QVariantList{row};
        receive("status",status);
        QTRY_COMPARE(window->property("modelCount").toInt(),0);
        QVERIFY(!item("studio")->property("usable").toBool());
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(item("installminimax"));
        QVERIFY(last("generate").isEmpty());
        backend->receive({{"event","modelSetup"},{"model","minimax"},
                          {"value",QVariantMap{{"stage","dependencies"}}}});
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        control(Qt::Key_Q);
        QTRY_VERIFY(popup("confirm"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(window->isVisible());
        row["ready"]=true;
        row["enabled"]=true;
        status["models"]=QVariantList{row};
        receive("status",status);
        backend->receive({{"event","modelSetupFinished"},{"model","minimax"}});
        QTRY_COMPARE(item("studio")->property("modelId").toString(),"minimax");
        QVERIFY(item("studio")->property("usable").toBool());
        QVERIFY(last("generate").isEmpty());
    }

    void filterLocalModels() {
        window->resize(1280,840);
        const QStringList native{"cpu","amd","intel","nvidia","vulkan"};
        const QStringList cuda{"nvidia","cuda"};
        const auto entry=[](const QString &id,const QString &name,const QStringList &hardware,bool compatible){
            return QVariantMap{{"id",id},{"name",name},{"ready",false},{"enabled",false},
                {"hardware",hardware},{"compatible",compatible},{"downloadBytes",4380940544LL},
                {"bundled",hardware.contains("vulkan")},{"search",(name+" "+id+" "+hardware.join(" ")).toLower()}};
        };
        auto blocked=entry("flash","ACE Music Flash",cuda,false);
        blocked["deviceError"]="An NVIDIA GPU is required.";
        auto turbo=entry("gguf-turbo","ACE-Step Turbo GGUF",native,true);
        const QVariantMap amd{{"backend","Vulkan"},{"vendor","amd"},{"name","Example AMD GPU"},{"id","Vulkan0"}};
        const QVariantMap rtx{{"backend","Vulkan"},{"vendor","nvidia"},{"name","NVIDIA RTX 3060"},{"id","Vulkan1"}};
        turbo["device"]=amd;
        status["config"]=QVariantMap{{"models","~/Models"},{"music","~/Music/Gen Tracks"}};
        status["gpuDevices"]=QVariantList{amd};
        status["cudaAvailable"]=false;
        status["models"]=QVariantList{blocked,turbo,entry("gguf-sft","ACE-Step SFT GGUF",native,true)};
        auto kokoro=entry("kokoro","Kokoro",{"cpu"},true);
        kokoro["voices"]=QStringList{"af_heart"};
        kokoro["bytes"]=353746785;
        auto qwen=entry("qwen","Qwen3-TTS",{"cpu","nvidia","cuda"},true);
        qwen["voices"]=QStringList{"serena"};
        qwen["bytes"]=2498383610LL;
        qwen["search"]="qwen3-tts serena";
        status["podcast"]=QVariantMap{{"engines",QVariantList{kokoro,qwen}}};
        artworkModels(false);
        QVERIFY(item("studio")->setProperty("modelId","gguf-turbo"));
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("installgguf-turbo"));
        QVERIFY(item("installgguf-sft"));
        QVERIFY(!item("installflash"));
        QVERIFY(click("modelHardware"));
        QTRY_VERIFY(popup("options"));
        const auto options=window->findChild<QObject *>("options");
        const auto choice=[options](int index){return options->property("choices").value<QJSValue>().property(index);};
        QCOMPARE(choice(3).property("label").toString(),"AMD · Vulkan");
        QCOMPARE(choice(4).property("label").toString(),"CPU");
        QCOMPARE(choice(5).property("label").toString(),"NVIDIA · CUDA");
        QCOMPARE(choice(6).property("label").toString(),"NVIDIA · Vulkan");
        QTRY_VERIFY(item("choice5")&&!item("choice5")->isEnabled());
        QVERIFY(item("modelSearch"));
        const auto searchWidth=item("modelSearch")->width();
        QVERIFY(searchWidth>0);
        capture("amdFilter");
        QVERIFY(clickOption("AMD · Vulkan"));
        QTRY_COMPARE(item("modelHardware")->property("value").toString(),"amd");
        QVERIFY(click("modelSearch"));
        type("turbo");
        QTRY_VERIFY(!item("installgguf-sft"));
        QVERIFY(item("installgguf-turbo"));
        QCOMPARE(item("modelSearch")->width(),searchWidth);
        capture("modelSearch");
        // Losing a device during a rescan clears the invalid target but keeps the query.
        turbo["device"]=rtx;
        status["models"]=QVariantList{blocked,turbo,entry("gguf-sft","ACE-Step SFT GGUF",native,true)};
        status["gpuDevices"]=QVariantList{rtx};
        receive("status",status);
        QTRY_COMPARE(item("modelHardware")->property("value").toString(),"compatible");
        QVERIFY(!item("installgguf-sft"));
        QVERIFY(click("modelHardware"));
        QTRY_VERIFY(popup("options"));
        QCOMPARE(choice(3).property("label").toString(),"NVIDIA · Vulkan");
        QCOMPARE(choice(4).property("label").toString(),"CPU");
        QVERIFY(choice(5).property("disabled").toBool());
        QVERIFY(clickOption("NVIDIA · Vulkan"));
        QTRY_COMPARE(item("modelHardware")->property("value").toString(),"nvidia");
        QTRY_VERIFY(item("installgguf-turbo"));
        QVERIFY(click("modelSearch"));
        control(Qt::Key_A);
        QTest::keyClick(window,Qt::Key_Backspace);
        QTRY_VERIFY(item("installgguf-sft"));
        QVERIFY(!item("installflash"));
        type("turbo");
        status["cudaAvailable"]=true;
        receive("status",status);
        QVERIFY(click("modelHardware"));
        QTRY_VERIFY(popup("options"));
        QCOMPARE(choice(3).property("label").toString(),"NVIDIA · CUDA");
        QCOMPARE(choice(4).property("label").toString(),"NVIDIA · Vulkan");
        capture("nvidiaFilter");
        QVERIFY(clickOption("NVIDIA · CUDA"));
        const auto resetVisible=[&](const QString &name) {
            auto *button=item(name);
            auto *list=item("localModelList");
            // The empty-state row becomes visible before Qt has moved the
            // list below it. Click only once the two no longer overlap.
            return button&&list&&button->height()>0&&
                button->mapToScene(QPointF(0,button->height())).y()<=list->mapToScene(QPointF()).y();
        };
        QTRY_VERIFY(resetVisible("modelShowAll"));
        QVERIFY(click("modelShowAll"));
        QTRY_VERIFY(item("installflash"));
        QVERIFY(item("installgguf-sft"));
        QVERIFY(click("installflash"));
        QTRY_VERIFY(popup("modelInstallDialog"));
        QVERIFY(!item("modelInstallDialogAccept")->isEnabled());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(click("artworkModels"));
        QTRY_VERIFY(item("installflux"));
        QVERIFY(click("modelHardware"));
        QTRY_VERIFY(popup("options"));
        QCOMPARE(choice(3).property("label").toString(),"NVIDIA · Vulkan");
        QCOMPARE(choice(4).property("label").toString(),"CPU");
        QVERIFY(clickOption("CPU"));
        QVERIFY(click("modelSearch"));
        type("qwen");
        QTRY_VERIFY(!item("installflux"));
        QVERIFY(item("installqwen-image"));
        QCOMPARE(item("modelSearch")->width(),searchWidth);
        QVERIFY(click("speechModels"));
        QTRY_VERIFY(item("speechSearch"));
        QTRY_COMPARE(item("speechSearch")->width(),searchWidth);
        QVERIFY(popup("settingsDialog"));
        QVERIFY(!popup("speechEngines"));
        QCOMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(item("speechSearch")->property("text").toString(),"");
        QVERIFY(click("speechSearch"));
        type("serena");
        QTRY_VERIFY(!item("setupVoice0"));
        QVERIFY(item("setupVoice1"));
        QVERIFY(click("speechHardware"));
        QTRY_VERIFY(popup("options"));
        QCOMPARE(choice(3).property("label").toString(),"NVIDIA · CUDA");
        QCOMPARE(choice(4).property("label").toString(),"CPU");
        QVERIFY(choice(5).property("disabled").toBool());
        QVERIFY(clickOption("CPU"));
        QVERIFY(click("speechSearch"));
        type("x");
        QTRY_VERIFY(resetVisible("speechShowAll"));
        QVERIFY(click("speechShowAll"));
        QTRY_VERIFY(item("setupVoice0"));
        QVERIFY(item("setupVoice1"));
        QVERIFY(click("artworkModels"));
        QTRY_VERIFY(item("modelSearch"));
        QCOMPARE(item("modelSearch")->property("text").toString(),"qwen");
        QCOMPARE(item("modelHardware")->property("value").toString(),"cpu");
        QVERIFY(!item("installflux"));
        QVERIFY(item("installqwen-image"));
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(last("local").isEmpty());
    }

    void physicalGpuSelection() {
        window->resize(1280,840);
        status["config"]=QVariantMap{{"models","~/Models"},{"music","~/Music/Gen Tracks"}};
        const auto model=[](QString id,QString name,qint64 bytes=0) {
            return QVariantMap{{"id",id},{"name",name},{"bundled",true},{"ready",bytes==0},
                {"enabled",bytes==0},{"compatible",true},{"downloadBytes",bytes},
                {"device",QVariantMap{{"backend","Vulkan"},{"name","NVIDIA GeForce RTX 3070"}}}};
        };
        status["models"]=QVariantList{
            model("minimax-gguf","MiniMax Music 3 GGUF"),
            model("gguf-turbo","ACE-Step Turbo GGUF"),
            model("gguf-sft","ACE-Step SFT GGUF",2549527936LL),
            model("sa3-small","Stable Audio 3 Small Music"),
            model("sa3-medium","Stable Audio 3 Medium",4613996192LL),
            QVariantMap{{"id","flash"},{"name","ACE Music Flash"},{"ready",true},
                {"enabled",true},{"compatible",false},{"busy",true},{"deviceError","Not enough free VRAM."}}};
        status["gpuDevices"]=QVariantList{
            QVariantMap{{"name","NVIDIA GeForce RTX 3070"},{"pci","0000:01:00.0"},{"id","Vulkan1"},{"shared",false}},
            QVariantMap{{"name","AMD Radeon Graphics"},{"pci","0000:04:00.0"},{"id","Vulkan0"},{"shared",true}}};
        artworkModels();
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("controlsflash"));
        QVERIFY(!item("installflash"));
        QVERIFY(item("installsa3-medium"));
        capture("built-in-engines");
        QVERIFY(click("ggufBackend"));
        QTRY_VERIFY(popup("options"));
        capture("gpu-selection");
        QVERIFY(clickOption("Vulkan0 · AMD Radeon Graphics · Shared memory"));
        QVERIFY(click("settingsDialogAccept"));
        const auto config=last("settings").value("config").toMap();
        QCOMPARE(config.value("gguf_backend").toString(),"vulkan");
        QCOMPARE(config.value("gguf_gpu").toString(),"0000:04:00.0");
        status["config"]=config;
        receive("status",status);
        backend->receive({{"event","settingsSaved"}});
        QTRY_COMPARE(item("ggufBackend")->property("value").toString(),"gpu:0000:04:00.0");
        QVERIFY(click("ggufBackend"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Automatic"));
        QVERIFY(click("settingsDialogAccept"));
        QVERIFY(last("settings").value("config").toMap().value("gguf_gpu").toString().isEmpty());
    }

    void hardwareReviewBeforeResuming() {
        window->resize(1180,780);
        const QVariantMap rtx{{"name","RTX 3060"},{"id","Vulkan1"},{"backend","Vulkan"},{"shared",false}};
        const QVariantMap integrated{{"name","Intel"},{"id","Vulkan0"},{"backend","Vulkan"},{"shared",true},
            {"fallback","RTX 3060 has 6144 MiB total."}};
        const QVariantMap small{{"id","sa3-small"},{"name","Small"},{"bundled",true},{"device",rtx},
            {"ready",true},{"enabled",true},{"compatible",true}};
        QVariantMap large{{"id","sa3-medium"},{"name","Medium"},{"bundled",true},{"device",integrated},
            {"ready",true},{"enabled",true},{"compatible",true}};
        status["models"]=QVariantList{large,small};
        status["gpuDevices"]=QVariantList{rtx,integrated};
        receive("status",status);
        QVERIFY(item("studio")->setProperty("modelId","sa3-small"));
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("selectedModelGpu"));
        QCOMPARE(item("selectedModelGpu")->property("text").toString(),"RTX 3060");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());

        auto r=recipe;
        r["model"]="sa3-medium";
        const QVariantMap job{{"id",45},{"recipe",r},{"state","queued"},{"stage",""},{"progress",0.0},{"number",1},{"total",1}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",true}});
        control(Qt::Key_3);
        page("queue");
        QVERIFY(click("queuePause"));
        QTRY_VERIFY(popup("hardwareReview"));
        QVERIFY(last("pause").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(last("pause").isEmpty());
        QVERIFY(click("queuePause"));
        QTRY_VERIFY(popup("hardwareReview"));
        QVERIFY(click("hardwareReviewAccept"));
        QTRY_VERIFY(last("pause").contains("paused"));
        QVERIFY(!last("pause").value("paused").toBool());
        QTRY_VERIFY(!modal());

        commands.clear();
        large.remove("device");
        large["compatible"]=false;
        large["deviceError"]="The selected GPU is unavailable.";
        status["models"]=QVariantList{large,small};
        receive("status",status);
        QVERIFY(click("queuePause"));
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("deviceNoticeReason"));
        QCOMPARE(item("deviceNoticeReason")->property("text").toString(),large["deviceError"].toString());
        QCOMPARE(item("modelHardware")->property("value").toString(),"all");
        QVERIFY(last("pause").isEmpty());
    }

    void ggufDeviceSelection() {
        window->resize(1280,840);
        QVariantMap gguf{{"id","minimax-gguf"},{"name","MiniMax Music 3 GGUF"},{"ready",false},
                         {"hardware",QStringList{"cpu","amd","intel","nvidia","vulkan"}},
                         {"enabled",false},{"downloadBytes",8760577408LL},{"spaceNeeded",8760577408LL},
                         {"path","~/.cache/gen-tracks/models/minimax-gguf"},
                         {"deviceError","Vulkan could not initialize a graphics device."}};
        status["config"]=QVariantMap{{"models","~/Models"},{"music","~/Music/Gen Tracks"},
                                     {"gguf_backend","vulkan"}};
        status["models"]=QVariantList{gguf};
        receive("status",status);
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QCOMPARE(item("ggufBackend")->property("value").toString(),"vulkan");
        QVERIFY(click("modelHardware"));
        QTRY_VERIFY(popup("options"));
        QTest::keyClick(window,Qt::Key_Up);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(item("modelHardware")->property("value").toString(),"cpu");
        QVERIFY(click("installminimax-gguf"));
        QTRY_VERIFY(popup("modelInstallDialog"));
        QVERIFY(!item("modelInstallDialogAccept")->isEnabled());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(click("ggufBackend"));
        QTRY_VERIFY(popup("options"));
        QTRY_VERIFY(item("choice1")&&!item("choice1")->isEnabled());
        QVERIFY(clickOption("CPU"));
        QTRY_VERIFY(!item("installminimax-gguf")->isEnabled());
        QVERIFY(click("settingsDialogAccept"));
        const auto config=last("settings").value("config").toMap();
        QCOMPARE(config.value("gguf_backend").toString(),"cpu");
        gguf.remove("deviceError");
        gguf["device"]=QVariantMap{{"backend","CPU"},{"name","Example CPU"}};
        gguf["downloadBytes"]=1234567890LL;
        gguf["weightBytes"]=8760577408LL;
        status["config"]=config;
        status["models"]=QVariantList{gguf};
        receive("status",status);
        backend->receive({{"event","settingsSaved"}});
        QTRY_VERIFY(item("installminimax-gguf")->isEnabled());
        QVERIFY(click("installminimax-gguf"));
        QTRY_VERIFY(item("modelDownloadSize"));
        QVERIFY(item("modelDownloadSize")->property("text").toString().contains("left to download"));
        QVERIFY(item("modelDownloadSize")->property("text").toString().contains("total"));
        QTRY_VERIFY(popup("modelInstallDialog"));
        QVERIFY(item("modelInstallDialogAccept")->isEnabled());
        capture("downloadGGUF");
        QVERIFY(last("installModel").isEmpty());
    }

    void localModelPanel() {
        window->resize(1280,840);
        QVariantMap mini{{"id","minimax"},{"name","MiniMax Music 3"},{"ready",false},
                         {"enabled",false},{"min",10},{"max",300},{"reference",false},
                         {"downloadBytes",8627184576LL},{"path","~/Models/Gen-Tracks/minimax"},
                         {"spaceNeeded",20627184576LL},{"spaceFree",129000000000LL},
                         {"source","https://huggingface.co/MiniMaxAI/MiniMax-Music3"}};
        QVariantMap gguf=mini;
        gguf["id"]="minimax-gguf";
        gguf["name"]="MiniMax Music 3 GGUF";
        gguf["downloadBytes"]=8760577408LL;
        gguf["spaceNeeded"]=8760577408LL;
        gguf["path"]="~/.cache/gen-tracks/models/minimax-gguf";
        gguf["device"]=QVariantMap{{"backend","Vulkan"},{"name","Example GPU"}};
        auto models=status["models"].toList();
        models << QVariantMap{{"id","xl-turbo"},{"name","ACE-Step XL Turbo"},{"ready",true}}
               << QVariantMap{{"id","sft"},{"name","ACE-Step SFT"},{"ready",true}}
               << gguf;
        auto tuning=status["options"].toMap()["tuning"].toMap();
        tuning["minimax"]=QVariantMap{{"steps",30},{"lm_guidance",1.7},{"guidance",1.7},
            {"top_k",50},{"thinking",false},{"normalize",true},{"fill_duration",true},{"sampler","euler"}};
        status["options"]=QVariantMap{{"tuning",tuning},{"defaults",tuning}};
        status["config"]=QVariantMap{{"models","~/Models"},{"music","~/Music/Gen Tracks"}};
        auto scan=[&] {
            auto catalog=models;
            catalog.insert(0,mini);
            status["models"]=catalog;
            receive("status",status);
            QTest::qWait(50);
        };
        scan();
        QVERIFY(click("promptInput"));
        type("breezy harp and marimba");
        item("studio")->setProperty("seconds",600);
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("settingsDialog"));
        QCOMPARE(window->property("modelCount").toInt(),5);
        QVERIFY(click("scanModels"));
        QVERIFY(!last("scanModels").isEmpty());
        const auto closeSetup = [&] {
            QTest::keyClick(window, Qt::Key_Escape);
            QTRY_COMPARE(window->property("dialogDepth").toInt(), 1);
        };
        for (bool missingTools : {false, true}) {
            mini["spaceFree"]=missingTools ? 129000000000LL : 1000000000LL;
            mini["requires"]=missingTools ? QStringList{"git"} : QStringList{};
            scan();
            QVERIFY(click("installminimax"));
            QTRY_VERIFY(popup("modelInstallDialog"));
            QVERIFY(!item("modelInstallDialogAccept")->isEnabled());
            closeSetup();
            QVERIFY(last("installModel").isEmpty());
        }
        mini["requires"]=QStringList{};
        scan();
        QVERIFY(click("installminimax"));
        QTRY_VERIFY(popup("modelInstallDialog"));
        QVERIFY(last("installModel").isEmpty());
        capture("downloadMiniMax");
        QVERIFY(click("modelInstallDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(last("installModel").value("model").toString(),"minimax");
        backend->receive({{"event","modelSetup"},{"model","minimax"},
                          {"value",QVariantMap{{"stage","weights"},{"detail","minimax_music3_dit_int8_convrot.safetensors"},
                                               {"received",4198000000LL},{"total",8627184576LL}}}});
        QTRY_VERIFY(item("stopminimax"));
        // Wait for the newly visible control to move into the button column.
        QTRY_VERIFY(item("stopminimax")->x()>item("stopminimax")->width());
        QTRY_VERIFY(!item("installminimax-gguf")->isEnabled());
        capture("localDownload");
        QVERIFY(click("stopminimax"));
        QVERIFY(!last("cancelInstall").isEmpty());
        backend->receive({{"event","modelSetupFinished"},{"model","minimax"},{"canceled",true}});
        QTRY_VERIFY(item("installminimax"));
        mini["ready"]=true;
        mini["enabled"]=true;
        scan();
        backend->receive({{"event","modelSetupFinished"},{"model","minimax"}});
        QTRY_COMPARE(window->property("modelCount").toInt(),6);
        QVERIFY(click("useminimax"));
        QTRY_COMPARE(item("studio")->property("modelId").toString(),"minimax");
        QCOMPARE(item("studio")->property("seconds").toInt(),300);
        QCOMPARE(item("studio")->property("maximum").toInt(),300);
        QCOMPARE(item("studio")->property("prompt").toString(),"breezy harp and marimba");
        capture("localModels");
        QVERIFY(click("enableminimax"));
        QCOMPARE(last("setModelEnabled").value("model").toString(),"minimax");
        QVERIFY(!last("setModelEnabled").value("enabled").toBool());
        mini["enabled"]=false;
        scan();
        QVERIFY(!item("studio")->property("usable").toBool());
        QCOMPARE(window->property("modelCount").toInt(),5);
        QVERIFY(click("enableminimax"));
        QVERIFY(last("setModelEnabled").value("enabled").toBool());
        mini["enabled"]=true;
        scan();
        QVERIFY(item("studio")->property("usable").toBool());
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("modelSettings"));
        QTRY_VERIFY(popup("tuningDialog"));
        QVERIFY(!item("thinking"));
        QVERIFY(!item("sampler"));
        QVERIFY(click("fillDuration"));
        QVERIFY(click("lmGuidancePlus"));
        QVERIFY(click("minimaxTopKMinus"));
        QVERIFY(click("saveTuning"));
        capture("minimaxTuning");
        QVERIFY(click("tuningDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("generate"));
        const auto r=last("generate").value("recipe").toMap();
        QCOMPARE(r.value("model").toString(),"minimax");
        QCOMPARE(r.value("seconds").toInt(),300);
        const auto options=r.value("settings").toMap();
        QCOMPARE(options.value("lm_guidance").toDouble(),1.8);
        QCOMPARE(options.value("top_k").toInt(),49);
        QVERIFY(!options.value("fill_duration").toBool());
    }

    void djFirstLocalModel() {
        QVariantMap row{{"id","minimax-gguf"},{"name","MiniMax Music 3 GGUF"},{"ready",false},
                        {"enabled",false},{"min",10},{"max",300},{"downloadBytes",8760577408LL}};
        status["models"]=QVariantList{row};
        receive("status",status);
        QTRY_COMPARE(window->property("modelCount").toInt(),0);
        QVERIFY(click("newDjSet"));
        QTRY_VERIFY(popup("djSetDialog"));
        QVERIFY(click("setExample"));
        QVERIFY(!item("djSetDialogAccept")->isEnabled());
        QVERIFY(click("setSetup"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(item("installminimax-gguf"));
        QVERIFY(last("generateSet").isEmpty());
        row["enabled"]=true;
        row["ready"]=true;
        status["models"]=QVariantList{row};
        receive("status",status);
        backend->receive({{"event","modelSetupFinished"},{"model","minimax-gguf"}});
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!popup("settingsDialog"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("model").toString(),"minimax-gguf");
        QVERIFY(!last("planSet").value("brief").toMap().value("intro").toString().isEmpty());
        QVERIFY(last("generateSet").isEmpty());
    }

    void djSetPlanner() {
        QVERIFY(click("newDjSet"));
        QTRY_VERIFY(popup("djSetDialog"));
        QVERIFY(!item("djSetDialogAccept")->isEnabled());
        QVERIFY(click("setExample"));
        QTRY_VERIFY(!last("planSet").isEmpty());
        const auto before=last("planSet");
        QVERIFY(click("setMinutesNumber"));
        control(Qt::Key_A);
        type("73");
        control(Qt::Key_Return);
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("minutes").toInt(),73);
        QVERIFY(click("setLength90"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("minutes").toInt(),90);
        backend->receive({{"event","setPlan"},{"token",before.value("token")},{"error","Stale reply"}});
        QVERIFY(!item("djSetDialogAccept")->isEnabled());
        QVERIFY(click("setTuning"));
        QTRY_VERIFY(popup("tuningDialog"));
        QVERIFY(click("stepsMinus"));
        QVERIFY(click("tuningDialogAccept"));
        QTRY_VERIFY(!popup("tuningDialog"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("settings").toMap().value("steps").toInt(),15);
        QVERIFY(last("tuning").isEmpty());
        QVERIFY(click("djSetDialogExtra"));
        QTRY_VERIFY(item("setFadePlus"));
        QVERIFY(click("setFadeMinus"));
        QVERIFY(click("setBpm"));
        type("120");
        capture("djSettings");
        QVERIFY(click("djSetDialogAccept"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("bpm").toInt(),120);
        auto request=last("planSet");
        auto brief=request.value("brief").toMap();
        QCOMPARE(brief.value("minutes").toInt(),90);
        QCOMPARE(brief.value("crossfade").toInt(),15);
        QVERIFY(!brief.value("intro").toString().isEmpty());
        QVERIFY(!brief.value("middle").toString().isEmpty());
        QVERIFY(!brief.value("ending").toString().isEmpty());
        brief["seed"]=1355;
        QVariantList parts;
        const QStringList names{"First Light","Undercurrent","Contour","Afterimage","Lift","Refraction","Parallax",
                                "In Orbit","Crosswind","Radiance","High Water","Spectrum","Overtone","Embers","Half Light","Horizon"};
        const int levels[]{25,32,40,61,64,67,70,73,76,83,89,94,93,89,85,78,49,36,21};
        for(int i=0;i<19;++i){
            const QString section=i<3?"intro":i<16?"middle":"ending";
            QVariantMap r{{"title",QString("After the tide · %1 · %2").arg(i+1,2,10,QChar('0')).arg(names.at(i%16))},
                {"key",i<2?"A minor":i<4?"E minor":"B minor"},{"seconds",i<8?299:298},{"prompt",brief.value("prompt")}};
            parts<<QVariantMap{{"start",i*283+qMin(i,8)},{"recipe",r},{"energy",levels[i]},{"section",section}};
        }
        QVariantMap plan{{"brief",brief},{"parts",parts},{"source_seconds",5670},{"seconds",5400}};
        backend->receive({{"event","setPlan"},{"token",request.value("token")},{"plan",plan}});
        QTRY_VERIFY(item("djSetDialogAccept")->isEnabled());
        QVERIFY(item("setSummary")->property("text").toString().contains("4:58–4:59"));
        capture("djSet");
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(item("setPart0"));
        QVERIFY(last("generateSet").isEmpty());
        capture("djPlan");
        QVERIFY(click("setPart0"));
        QTRY_VERIFY(item("setPart0")->property("expanded").toBool());
        QVERIFY(click("djSetDialogAccept"));
        auto submission=last("generateSet");
        QCOMPARE(submission.value("expected").toInt(),19);
        QVERIFY(!submission.value("allow_cloud").toBool());
        QCOMPARE(submission.value("brief").toMap(),brief);
        backend->receive({{"event","setQueued"},{"value",QVariantMap{{"playlist",7},{"batch",20}}}});
        QTRY_VERIFY(!modal());
        page("queue");
        QVERIFY(item("studio")==nullptr);
        QTest::keyClick(window,Qt::Key_D,Qt::AltModifier|Qt::ControlModifier);
        QTRY_VERIFY(popup("djSetDialog"));
        QVERIFY(item("setName")->property("text").toString().isEmpty());
    }

    void djEditsAndExplicitCloudConsent() {
        enableCloud();
        account("ace");
        account("openrouter");
        QVERIFY(click("newDjSet"));
        QTRY_VERIFY(popup("djSetDialog"));
        QVERIFY(click("setModel"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice3"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("setIdeaInput"));
        type("two minutes of dusk house");
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("prompt").toString(),"two minutes of dusk house");
        auto reply=[&](){
            const auto request=last("planSet");
            auto b=request.value("brief").toMap();
            b["bpm"]=120;b["minutes"]=2;b["crossfade"]=13;b["title"]="Dusk";
            QVariantList parts;
            const auto ideas=b.value("ideas").toList();
            for(int n=0;n<3;n++){
                const auto edit=ideas.value(n).toMap();
                QVariantMap r{{"title",edit.value("title","Cue")},{"seconds",n<2?49:48},{"model","ace-cloud"},
                    {"prompt","House at sunset"},{"key","C major"}};
                parts<<QVariantMap{{"recipe",r},{"energy",60},{"start",n*36},{"section",n==0?"intro":n==1?"middle":"ending"},
                       {"arrangement",edit.value("arrangement","a warm pulse")}};
            }
            backend->receive({{"event","setPlan"},{"token",request.value("token")},{"plan",QVariantMap{
                {"brief",b},{"parts",parts},{"source_seconds",146},{"seconds",120}
            }}});
        };
        QCOMPARE(last("planSet").value("brief").toMap().value("model").toString(),"ace-cloud");
        reply();
        QTRY_VERIFY(item("djSetDialogAccept")->isEnabled());
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(item("editSetPart0"));
        QVERIFY(click("editSetPart0"));
        QTRY_VERIFY(popup("djPartDialog"));
        QVERIFY(click("setPartName"));control(Qt::Key_A);type("dusk");
        QVERIFY(click("djPartDialogAccept"));
        QTRY_VERIFY(!popup("djPartDialog"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("ideas").toList().value(0).toMap().value("title").toString(),"dusk");
        reply();
        QVERIFY(click("suggestSetTitles"));
        QTRY_VERIFY(popup("trackTitles")&&item("proposedTitle1"));
        QVERIFY(!item("proposedTitle0")->isEnabled());
        QVERIFY(click("proposedTitle1"));
        control(Qt::Key_A);type("long pier");
        QVERIFY(click("trackTitlesAccept"));
        QTRY_VERIFY(!popup("trackTitles"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("ideas").toList().size(),2);
        const auto ideas=last("planSet")["brief"].toMap()["ideas"].toList();
        QCOMPARE(ideas.at(0).toMap()["title"].toString(),"dusk");
        QCOMPARE(ideas.at(1).toMap()["title"].toString(),"long pier");
        QCOMPARE(ideas.at(1).toMap()["arrangement"].toString(),"a warm pulse");
        reply();
        QVERIFY(click("suggestSet"));
        QTRY_VERIFY(popup("djWriter"));
        QVERIFY(last("local").isEmpty() && last("generateSet").isEmpty());
        QVERIFY(click("djWriterAccept"));
        auto writing=last("local");
        QCOMPARE(writing.value("task").toMap().value("kind").toString(),"setWriter");
        QVERIFY(writing.value("task").toMap().value("allow_cloud").toBool());
        QVariantList suggestions;
        for(const QString &name:QStringList{"Violet","Blue","Amber"})
            suggestions<<QVariantMap{{"title",name},{"arrangement","ringing mallets"}};
        QVariantMap proposal{{"plan",QVariantMap{{"brief",QVariantMap{{"ideas",suggestions}}}}}};
        backend->receive({{"event","localResult"},{"token",writing.value("token")},{"value",proposal}});
        QTRY_COMPARE(item("djWriterAccept")->property("text").toString(),"Use ideas");
        QVERIFY(click("djWriterAccept"));
        QTRY_COMPARE(last("planSet").value("brief").toMap().value("ideas").toList().size(),3);
        reply();
        QTRY_VERIFY(!popup("djWriter"));
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(popup("cloudConfirm"));
        QVERIFY(last("generateSet").isEmpty());
        QCOMPARE(item("batchEstimate")->property("text").toString(),"$0.36");
        QVERIFY(click("cloudConfirmAccept"));
        QTRY_VERIFY(last("generateSet").value("allow_cloud").toBool());
        QCOMPARE(last("generateSet").value("expected").toInt(),3);
        QCOMPARE(last("generateSet").value("brief").toMap().value("ideas").toList(),suggestions);
    }


    void mixExistingPlaylist() {
        QVERIFY(click("playlist0"));
        QVERIFY(click("search"));
        type("night");
        QVERIFY(click("newDjSet"));
        QTRY_VERIFY(popup("playlistMixDialog"));
        QTRY_VERIFY(!last("planPlaylistMix").isEmpty());
        auto request=last("planPlaylistMix");
        auto mix=request.value("mix").toMap();
        QCOMPARE(mix.value("playlist").toInt(),7);
        QCOMPARE(mix.value("crossfade").toInt(),8);
        QVERIFY(mix.value("minutes").isNull());
        const QVariantList sources{2,1};
        auto plan=QVariantMap{{"tracks",sources},{"seconds",116}};
        backend->receive({{"event","playlistMixPlan"},{"token",request.value("token")},{"plan",plan}});
        QTRY_VERIFY(item("playlistMixDialogAccept")->isEnabled());
        QCOMPARE(item("mixLength")->property("text").toString(),"1:56");
        capture("playlistMix");
        QVERIFY(click("mixExact"));
        QTRY_COMPARE(last("planPlaylistMix").value("mix").toMap().value("minutes").toInt(),2);
        QVERIFY(!item("playlistMixDialogAccept")->isEnabled());
        QVERIFY(click("mixMinutesMinus"));
        QTRY_COMPARE(last("planPlaylistMix").value("mix").toMap().value("minutes").toInt(),1);
        plan["seconds"]=60;
        backend->receive({{"event","playlistMixPlan"},{"token",last("planPlaylistMix").value("token")},{"plan",plan}});
        QTRY_VERIFY(item("playlistMixDialogAccept")->isEnabled());
        QVERIFY(click("playlistMixDialogAccept"));
        QCOMPARE(last("mixPlaylist").value("expected").toList(),sources);
        QCOMPARE(last("mixPlaylist").value("mix").toMap().value("minutes").toInt(),1);
        QVERIFY(last("generateSet").isEmpty());
        backend->receive({{"event","playlistMixQueued"},{"value",QVariantMap{{"playlist",7},{"batch",22}}}});
        QTRY_VERIFY(!modal());
        page("playlist");
        QVariantMap job{{"id",22},{"batch",22},{"dj_set",true},{"number",1},{"total",1},{"recipe",QVariantMap{{"model","dj-mix"},{"seconds",60},{"title","Morning"}}},
            {"state","running"},{"stage","mixing"},{"playlist",7},{"progress",0.3},{"error",""}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",false}});
        QTRY_VERIFY(item("mixStatus"));
        QCOMPARE(item("mixStatus")->property("text").toString(),"Continuous mix");
        QCOMPARE(item("mixBar")->property("progress").toDouble(),0.3);
        QTest::keyClick(window,Qt::Key_D,Qt::AltModifier|Qt::ControlModifier);
        QTRY_VERIFY(popup("playlistMixDialog"));
        QVERIFY(click("playlistMixDialogExtra"));
        QTRY_VERIFY(popup("djSetDialog"));
        QCOMPARE(item("setDestination")->property("value").toInt(),7);
        capture("playlistGenerateSet");
        QVERIFY(click("setDestination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QTRY_COMPARE(item("setDestination")->property("value").toInt(),0);
    }

    void djPlaylistWhileRendering() {
        tracks["playlists"]=QVariantList{QVariantMap{{"id",7},{"name","Coastline"},{"members",QVariantList{1}}}};
        receive("library",tracks);
        QVariantList jobs;
        for(int i=1;i<=4;++i){
            auto r=recipe;
            r["model"]=i==4?"dj-mix":"turbo";
            r["seconds"]=i==4?60:24;
            jobs<<QVariantMap{{"id",i},{"batch",1},{"dj_set",true},{"number",i},{"total",4},{"recipe",r},
                {"state",i==1?"complete":i==2?"running":"queued"},{"stage","diffusion"},
                {"playlist",i==4?0:7},{"progress",i==1?1:0},{"track",i==1?1:0},{"error",""}};
        }
        QVariantMap speeds{{"turbo",QVariantMap{{"speed",2.},{"samples",1}}}};
        receive("queue",QVariantMap{{"jobs",jobs},{"paused",false},{"rates",speeds}});
        backend->receive({{"event","progress"},{"id",2},{"stage","diffusion"},{"progress",0.5}});
        QVERIFY(click("playlist0"));
        page("playlist");
        QTRY_VERIFY(item("mixStatus"));
        QCOMPARE(item("mixStatus")->property("text").toString(),"1 of 3 tracks ready");
        QCOMPARE(item("mixBar")->property("progress").toDouble(),0.375);
        QVERIFY(!item("playMix"));
        capture("djProgress");
        QVERIFY(click("mixQueue"));
        page("queue");
        QVERIFY(item("queueStats")->property("untilMix").toBool());
        QCOMPARE(item("queueStats")->property("remaining").toInt(),24);
    }

    void djFinishShortCloudSet() {
        enableCloud();
        account("ace");
        auto r=recipe;
        r["model"]="dj-mix";
        r["seconds"]=3600;
        const QVariantMap extra{{"count",2},{"seconds",320},{"model","ace-cloud"}};
        QVariantList jobs{QVariantMap{{"id",34},{"recipe",r},{"state","failed"},{"stage","shortSet"},
            {"number",14},{"total",14},{"batch",21},{"progress",0.01},{"error","More recordings needed."},{"extra",extra}}};
        receive("queue",QVariantMap{{"jobs",jobs},{"paused",false}});
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0Fill"));
        QVERIFY(!item("job0Retry"));
        QVERIFY(click("job0Fill"));
        QTRY_VERIFY(popup("cloudConfirm"));
        QCOMPARE(item("batchEstimate")->property("text").toString(),"$0.24");
        QVERIFY(last("finishSet").isEmpty());
        QVERIFY(click("cloudConfirmAccept"));
        QTRY_COMPARE(last("finishSet").value("id").toInt(),34);
        QCOMPARE(last("finishSet").value("expected").toInt(),2);
        QVERIFY(last("finishSet").value("allow_cloud").toBool());
    }

    void djPlaylistAndCues() {
        auto songs=tracks.value("tracks").toList();
        auto mix=songs.first().toMap();
        auto meta=mix.value("meta").toMap();
        meta["title"]="Morning · DJ set";
        mix["meta"]=meta;
        mix["id"]=7;
        auto r=recipe;
        r["model"]="dj-mix";
        mix["recipe"]=r;
        mix["source"]="mix";
        QVariantList cues;
        for(int i=0;i<3;++i)
            cues<<QVariantMap{{"track",i+1},{"title","Original"},{"start",20*i},{"overlap",i?6:0}};
        mix["dj"]=QVariantMap{{"playlist",7},{"brief",QVariantMap{{"title","Morning"},{"model","turbo"}}},{"cues",cues}};
        songs<<mix;
        tracks["tracks"]=songs;
        tracks["playlists"]=QVariantList{QVariantMap{{"id",7},{"name","Morning"},{"mix",7},{"members",QVariantList{1,2,3}}}};
        receive("library",tracks);
        QVariantList jobs{QVariantMap{{"id",4},{"recipe",r},{"state","complete"},{"number",4},
            {"total",4},{"batch",1},{"track",7},{"progress",1},{"error",""}}};
        receive("queue",QVariantMap{{"jobs",jobs},{"paused",false}});
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0Play"));
        QVERIFY(click("job0Play"));
        QTRY_VERIFY(playing());
        QCOMPARE(item("player")->property("order").toList(),QVariantList{7});
        QVERIFY(click("job0Play"));
        QTRY_VERIFY(!playing());
        QVERIFY(click("job0More"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        page("playlist");
        QTRY_COMPARE(item("trackList")->property("count").toInt(),3);
        QVERIFY(click("playMix"));
        QTRY_VERIFY(playing());
        QCOMPARE(last("played").value("id").toInt(),7);
        QCOMPARE(item("player")->property("order").toList().size(),1);
        capture("djPlaylist");
        QVERIFY(click("mixCues"));
        QTRY_VERIFY(popup("cueDialog"));
        QVERIFY(click("cue1"));
        QTRY_VERIFY(item("player")->property("position").toDouble()>=19.);
        capture("djCues");
        QVERIFY(click("cueOriginal2"));
        QTRY_COMPARE(last("played").value("id").toInt(),3);
        QVERIFY(click("cueDialogAccept"));
        QTRY_VERIFY(popup("exportSet"));
        QVERIFY(!item("exportPattern"));
        QVERIFY(click("exportSetAccept"));
        emit picker.folderSelected(QUrl::fromLocalFile(temp.path()));
        QTRY_COMPARE(last("exportDjSet").value("id").toInt(),7);
        QCOMPARE(last("exportDjSet").value("path").toString(),temp.filePath("Morning"));
        QCOMPARE(last("exportDjSet").value("format").toString(),"flac");
        backend->receive({{"event","copies"},{"path",temp.path()}});
        QTRY_VERIFY(!popup("exportSet"));
    }


    void reviewGenreBeforeMixingStyles() {
        auto *studio=item("studio");
        const QString prompt="EDM, melodic progressive house, trance, 132 BPM, instrumental";
        studio->setProperty("genre","Techno");
        studio->setProperty("prompt",prompt);
        control(Qt::Key_Return);
        QTRY_VERIFY(popup("genreReview"));
        auto *dialog=window->findChild<QObject *>("genreReview");
        QCOMPARE(dialog->property("found").toString(),"Progressive House");
        QCOMPARE(dialog->property("selected").toString(),"Techno");
        QVERIFY(last("generate").isEmpty());
        capture("genreReview");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("genre").toString(),"Techno");
        QVERIFY(last("generate").isEmpty());
        control(Qt::Key_Return);
        QTRY_VERIFY(item("genreReviewAccept"));
        QVERIFY(click("genreReviewAccept"));
        QTRY_COMPARE(last("generate")["recipe"].toMap()["genre"].toString(),"Progressive House");
        QCOMPARE(last("generate")["recipe"].toMap()["prompt"].toString(),prompt);
        backend->receive({{"event","enqueued"},{"ids",QVariantList{1}}});
        QTRY_VERIFY(!modal());
        studio->setProperty("genre","Techno");
        control(Qt::Key_Return);
        QTRY_VERIFY(item("genreReviewExtra"));
        QVERIFY(click("genreReviewExtra"));
        QTRY_COMPARE(last("generate")["recipe"].toMap()["genre"].toString(),"Techno");
        backend->receive({{"event","enqueued"},{"ids",QVariantList{2}}});
        QTRY_VERIFY(!modal());
        studio->setProperty("prompt","Popular technology and an instrumental beat");
        control(Qt::Key_Return);
        QTRY_COMPARE(last("generate")["recipe"].toMap()["prompt"].toString(),studio->property("prompt").toString());
        QVERIFY(!popup("genreReview"));
    }


    void studioCollectionPlan(){
        window->resize(1300,830);
        auto *studio=item("studio");
        studio->setProperty("prompt","Deep house, sunlight through the windows of a moving train.");
        studio->setProperty("genre","Deep House");
        studio->setProperty("title","Window Seat");
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        QVERIFY(click("batchMode"));
        capture("batch-menu");
        QVERIFY(clickOption("Collection"));
        QTRY_COMPARE(studio->property("batchMode").toString(),"collection");
        QCOMPARE(studio->property("count").toInt(),5);
        QVERIFY(!item("studioTitles"));
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("batchPlanner"));
        QVERIFY(last("generate").isEmpty()&&last("local").isEmpty());
        QCOMPARE(item("batchWriter")->property("value").toString(),"qwen3-4b");
        capture("batch-setup");
        QVERIFY(click("batchDiversity",0.91));
        QVERIFY(studio->property("diversity").toInt()>85);
        QVERIFY(click("batchPlannerAccept"));
        auto request=last("local");
        const auto task=request["task"].toMap();
        QCOMPARE(task["kind"].toString(),"planBatch");
        const auto input=task["request"].toMap();
        QCOMPARE(input["count"].toInt(),5);
        QCOMPARE(input["writer"].toString(),"qwen3-4b");
        QVERIFY(!input.contains("allow_cloud"));
        QStringList names{"Through the Glass","Lazy Train","Rolling Questions","Skimming Notes","Twisting Echoes"};
        QStringList keys{"A minor","C major","G major","E minor","B minor"};
        QVariantList ideas;
        for(int i=0;i<5;++i)ideas<<QVariantMap{{"title",names[i]},{"key",keys[i]},{"bpm",116+i*2},
            {"prompt",i==0?QString("Sunlight through the windows of a moving train. Electric piano plays a high refrain over a rolling bass pulse. Let the groove stretch out, then bring the main theme in for the last third."):QString("A distinct musical direction for ")+names[i]}};
        const QVariantMap plan{{"tracks",ideas},{"name","Window Seat"},{"mode","collection"},{"diversity",input["diversity"]},{"instant_prompts",QVariantList{2}}};
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"plan",plan}}}});
        QTRY_VERIFY(item("batchTrackTitle"));
        QCOMPARE(item("batchTrackTitle")->property("text").toString(),names[0]);
        capture("batch-review");
        QVERIFY(last("generate").isEmpty());
        QVERIFY(click("batchNext"));
        QCOMPARE(item("batchTrackTitle")->property("text").toString(),names[1]);
        QVERIFY(item("batchPromptLabel")->property("text").toString().contains("Instant"));
        QVERIFY(click("batchTrackTitle"));
        control(Qt::Key_A);type("rolling questions");
        QVERIFY(!item("batchPlannerAccept")->isEnabled());
        control(Qt::Key_A);type("slow train");
        QVERIFY(click("batchTrackPromptInput"));
        control(Qt::Key_A);type("rubbery bass with a gentle swing");
        QCOMPARE(item("batchPromptLabel")->property("text").toString(),"Prompt");
        QVERIFY(click("batchTempo"));
        control(Qt::Key_A);type("123");
        QVERIFY(click("batchKey"));QVERIFY(clickOption("D minor"));
        QVERIFY(click("batchDestination"));QVERIFY(clickOption("Morning"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(studio->property("resumable").toBool());
        QVERIFY(last("generate").isEmpty());
        const auto draft=last("draft")["value"];
        receive("draft",draft);
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("batchPlanner"));
        QCOMPARE(last("local")["token"],request["token"]);
        QCOMPARE(item("batchTrackTitle")->property("text").toString(),"slow train");
        QVERIFY(click("batchPlannerExtra"));
        QTRY_VERIFY(item("batchWriter"));
        QTest::qWait(65);
        QVERIFY(click("batchPlannerAccept"));
        QTRY_VERIFY(popup("confirm"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!window->findChild<QObject *>("confirm")->property("visible").toBool());
        QCOMPARE(last("local")["token"],request["token"]);
        QVERIFY(click("batchPlannerExtra"));
        QTRY_VERIFY(item("batchTrackTitle"));
        QTest::qWait(65);
        QCOMPARE(item("batchTrackTitle")->property("text").toString(),"slow train");
        QVERIFY(click("batchPlannerAccept"));
        const auto action=last("generate");
        QCOMPARE(action["playlist"].toInt(),7);
        const auto songs=action["plan"].toMap()["tracks"].toList();
        QCOMPARE(songs.size(),5);
        QCOMPARE(songs[1].toMap()["title"].toString(),"slow train");
        QCOMPARE(songs[1].toMap()["prompt"].toString(),"rubbery bass with a gentle swing");
        QCOMPARE(songs[1].toMap()["bpm"].toInt(),123);
        QCOMPARE(songs[1].toMap()["key"].toString(),"D minor");
        QCOMPARE(songs[4],ideas[4]);
        QVERIFY(!action.contains("allow_cloud"));
        backend->receive({{"event","enqueued"},{"ids",QVariantList{1,2,3,4,5}},{"playlist",7},{"planned",true}});
        QTRY_VERIFY(!modal());
        QVERIFY(!studio->property("resumable").toBool());
        QCOMPARE(studio->property("destination").toInt(),7);
    }

    void studioPlanChecksDeviceAtRender(){
        window->resize(1280,840);
        auto *studio=item("studio");
        QVERIFY(studio);
        QVERIFY(!window->findChild<QObject *>("batchPlanner"));
        QVariantMap model{{"id","sa3-medium"},{"name","Medium"},{"bundled",true},
            {"ready",true},{"enabled",true},{"compatible",false},
            {"deviceError","The selected GPU is unavailable."}};
        status["models"]=QVariantList{model};
        receive("status",status);
        studio->setProperty("modelId","sa3-medium");
        studio->setProperty("genre","House");
        studio->setProperty("count",2);
        studio->setProperty("batchMode","album");
        QVERIFY(!studio->property("usable").toBool());
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("batchPlanner"));
        QCOMPARE(studio->property("prompt").toString(),"House");
        QVERIFY(click("batchPlannerAccept"));
        const auto request=last("local");
        QCOMPARE(request["task"].toMap()["kind"].toString(),"planBatch");
        const QVariantList songs{
            QVariantMap{{"title","Dawn"},{"prompt","Soft chords"},{"bpm",120},{"key","D minor"}},
            QVariantMap{{"title","Dusk"},{"prompt","A rolling bassline"},{"bpm",122},{"key","F major"}}};
        const QVariantMap plan{{"tracks",songs},{"name","House Album"},{"mode","album"},{"diversity",45}};
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"plan",plan}}}});
        QTRY_VERIFY(item("batchTrackTitle"));
        QVERIFY(click("batchPlannerAccept"));
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("deviceNoticeReason"));
        QCOMPARE(item("deviceNoticeReason")->property("text").toString(),model["deviceError"].toString());
        QVERIFY(last("generate").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(popup("batchPlanner"));

        model.remove("deviceError");
        model["compatible"]=true;
        model["device"]=QVariantMap{{"backend","CPU"},{"name","CPU"},{"fallback","GPU memory is in use."}};
        status["models"]=QVariantList{model};
        receive("status",status);
        QTRY_VERIFY(studio->property("usable").toBool());
        QVERIFY(click("batchPlannerAccept"));
        QTRY_VERIFY(popup("hardwareReview"));
        QVERIFY(last("generate").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(last("generate").isEmpty());
        QVERIFY(click("batchPlannerAccept"));
        QTRY_VERIFY(popup("hardwareReview"));
        QVERIFY(click("hardwareReviewAccept"));
        QTRY_COMPARE(last("generate")["plan"].toMap()["tracks"].toList(),songs);
        QCOMPARE(last("local")["token"],request["token"]);
    }

    void studioAlbumPlan(){
        enableCloud();
        window->resize(1200,860);
        auto *studio=item("studio");
        studio->setProperty("genre","Jazz");
        studio->setProperty("count",12);
        studio->setProperty("keyName","D minor");
        studio->setProperty("modelId","lyria-4");
        studio->setProperty("bpm",103);
        QVERIFY(click("batchMode"));
        QVERIFY(clickOption("Album"));
        QTRY_COMPARE(studio->property("count").toInt(),12);
        QTRY_COMPARE(studio->property("batchMode").toString(),"album");
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("batchPlanner"));
        QCOMPARE(studio->property("prompt").toString(),"Jazz");
        QCOMPARE(studio->property("diversity").toInt(),45);
        QVERIFY(click("batchWriter"));QVERIFY(clickOption("OpenRouter"));
        account("openrouter");
        capture("album-consent");
        QVERIFY(last("generate").isEmpty()&&last("local").isEmpty());
        QVERIFY(click("batchPlannerAccept"));
        const auto first=last("local");
        const auto r=first["task"].toMap()["request"].toMap();
        QCOMPARE(r["writer"].toString(),"openrouter");
        QCOMPARE(r["count"].toInt(),12);
        QVERIFY(r["allow_cloud"].toBool());
        QVERIFY(!r["remote"].toString().isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(last("stopLocal")["token"],first["token"]);
        QVERIFY(popup("batchPlanner"));
        // The progress view has just switched back to the taller setup view.
        QTest::qWait(70);
        QVERIFY(click("batchWriter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Instant"));
        QVERIFY(click("batchPlannerAccept"));
        auto next=last("local");
        auto local=next["task"].toMap()["request"].toMap();
        QCOMPARE(local["writer"].toString(),"instant");
        QVERIFY(!local.contains("allow_cloud")&&!local.contains("remote"));
        QVERIFY(next["token"]!=first["token"]);
        backend->receive({{"event","localResult"},{"token",first["token"]},{"error","Canceled"}});
        QVariantList rows;
        for(int i=0;i<12;++i)rows<<QVariantMap{{"title",QString("Tune %1").arg(i+1)},{"key","D minor"},{"bpm",103},
            {"prompt",QString("Jazz at the end of the line %1").arg(i)}};
        const QVariantMap plan{{"tracks",rows},{"name","Jazz Album"},{"mode","album"},{"diversity",45}};
        backend->receive({{"event","localResult"},{"token",next["token"]},
            {"value",QVariantMap{{"plan",plan},{"keyLocked",true},{"tempoLocked",true}}}});
        QTRY_VERIFY(item("batchTrackTitle"));
        QVERIFY(!item("batchTempo")->isEnabled()&&!item("batchKey")->isEnabled());
        for(int i=1;i<12;++i)QVERIFY(click("batchNext"));
        QTRY_COMPARE(item("batchTrackTitle")->property("text").toString(),"Tune 12");
        capture("album-last");
        QVERIFY(click("batchPlannerAccept"));
        QTRY_VERIFY(popup("cloudConfirm"));
        QVERIFY(last("generate").isEmpty());
        account("lyria");
        QVERIFY(click("cloudConfirmAccept"));
        const auto action=last("generate");
        QCOMPARE(action["count"].toInt(),12);
        QVERIFY(action["allow_cloud"].toBool());
        QVERIFY(!action["allow_reference_upload"].toBool());
        QCOMPARE(action["plan"].toMap()["mode"].toString(),"album");
        QVERIFY(action["playlist"].isNull());
    }

    void studioPlanLimitsAndLanguages(){
        connect(translator.get(),&Translator::changed,engine.get(),&QQmlEngine::retranslate);
        QFile language(temp.filePath("language"));
        window->resize(1030,710);
        auto *studio=item("studio");
        studio->setProperty("modelId","turbo");
        studio->setProperty("title","Morning");
        studio->setProperty("genre","Deep House");
        studio->setProperty("prompt","Late afternoon sun");
        studio->setProperty("batchMode","collection");
        studio->setProperty("count",2);
        control(Qt::Key_Return);
        QTRY_VERIFY(popup("batchPlanner"));
        QVERIFY(!item("batchPlannerAccept")->isEnabled()); // playlist already exists
        QVERIFY(click("batchName"));control(Qt::Key_A);type("window seat");
        for(const QString &code:QStringList{"da","ar","en"}){
            QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
            language.write(code.toLatin1());language.close();
            QTRY_COMPARE(translator->language(),code);
            QCOMPARE(translator->rtl(),code=="ar");
            QTRY_COMPARE(item("batchPlannerAccept")->property("text").toString(),
                QCoreApplication::translate("BatchPlanner","Create plan"));
            capture("batch-setup-"+code);
        }
        QVERIFY(language.remove());
        QVERIFY(click("batchPlannerAccept"));
        auto *dialog=window->findChild<QObject *>("batchPlanner");
        const auto request=last("local");
        backend->receive({{"event","localResult"},{"token",request["token"]},{"error","Try another writer"}});
        QTRY_COMPARE(dialog->property("issue").toString(),"Try another writer");
        QTest::qWait(75);
        QVERIFY(click("batchPlannerAccept"));
        const auto plan=QVariantMap{{"mode","collection"},{"name","window seat"},{"diversity",75},
            {"tracks",QVariantList{
                QVariantMap{{"title","First"},{"prompt","Soft keys"},{"bpm",123},{"key","A major"}},
                QVariantMap{{"title","Second"},{"prompt","Warm bass"},{"bpm",118},{"key","D minor"}}}}};
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",QVariantMap{
            {"plan",plan},{"captionLimits",QVariantList{511,511}}}}});
        QTRY_VERIFY(item("batchTrackPromptInput"));
        QTRY_VERIFY(item("batchPlannerAccept")->isEnabled());
        item("batchTrackPromptInput")->setProperty("text",QString(500,'a'));
        QTRY_VERIFY(!item("batchPlannerAccept")->isEnabled()); // 12 character prefix
        item("batchTrackPromptInput")->setProperty("text",QString(499,'a'));
        QTRY_VERIFY(item("batchPlannerAccept")->isEnabled());
        item("batchTrackPromptInput")->setProperty("text","Warm bass!");
        QTRY_VERIFY(!item("batchPlannerAccept")->isEnabled());
        QTRY_VERIFY(item("batchFix"));
        QTest::qWait(75);
        QVERIFY(click("batchFix"));
        QTRY_COMPARE(item("batchTrackTitle")->property("text").toString(),"Second");
        type("dub chords");
        QTRY_VERIFY(item("batchPlannerAccept")->isEnabled());
        QVERIFY(last("generate").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
    }

    void studioLargePlanSmallWindow(){
        auto *studio=item("studio");
        window->resize(600,440);
        QTest::qWait(70);
        studio->setProperty("genre","House");
        studio->setProperty("count",100);
        capture("batch-small-studio");
        QVERIFY(click("batchMode"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Collection"));
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("batchPlanner"));
        capture("batch-small-setup");
        QVERIFY(click("batchPlannerAccept"));
        QVariantList rows;
        for(int i=0;i<100;++i)rows<<QVariantMap{{"title",QString("Track %1").arg(i+1)},{"key","A minor"},{"bpm",118},
            {"prompt",QString("A rolling bassline and syncopated chords %1").arg(i+1)}};
        const QVariantMap plan{{"tracks",rows},{"name","House Collection"},{"mode","collection"},{"diversity",75}};
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",QVariantMap{{"plan",plan}}}});
        QTRY_VERIFY(item("batchTrackTitle"));
        capture("batch-small-review");
        auto *dialog=window->findChild<QObject *>("batchPlanner");
        QVERIFY(QMetaObject::invokeMethod(dialog,"select",Q_ARG(QVariant,99)));
        QTRY_COMPARE(item("batchTrackTitle")->property("text").toString(),"Track 100");
        QTRY_VERIFY(item("batchRow99"));
        capture("batch-small-last");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(studio->property("resumable").toBool());
        QVERIFY(last("generate").isEmpty());
    }

    void nameStudioBatch(){
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Unavailable"},{"id","other"},{"ready",false},{"titles",true}}
        }}};
        receive("status",status);
        auto *studio=item("studio");
        QVERIFY(studio&&!item("studioTitles"));
        studio->setProperty("prompt","Jazzy blues house with Rhodes, muted trumpet and tenor sax on a riverboat at midnight.");
        QVERIFY(click("countPlus"));QVERIFY(click("countPlus"));
        capture("titles-studio");
        QVERIFY(click("studioTitles"));
        QTRY_VERIFY(popup("trackTitles"));
        auto request=last("local");
        auto task=request["task"].toMap();
        QCOMPARE(task["kind"].toString(),"titles");
        QCOMPARE(task["sources"].toList().size(),3);
        QVERIFY(task["writer"].toString().isEmpty());
        QVERIFY(!item("trackTitlesAccept")->isEnabled());
        auto respond=[&](const QStringList &names){
            backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",QVariantMap{{"titles",names}}}});
        };
        respond({"Midnight Brass","Blue Rhodes","Tenor After Hours"});
        QTRY_VERIFY(item("trackTitlesAccept")->isEnabled());
        QVERIFY(click("rewriteTitles"));
        QCOMPARE(last("local")["task"].toMap()["writer"].toString(),"qwen3-4b");
        QCOMPARE(last("local")["task"].toMap()["kind"].toString(),"titles");
        QVERIFY(last("generate").isEmpty());
        const QStringList names{"Riverboat Lullaby","Sax in the Dark","Midnight Current"};
        respond(names);
        QTRY_VERIFY(item("proposedTitle1"));
        QTRY_COMPARE(item("proposedTitle1")->property("text").toString(),names[1]);
        capture("titles-draft");
        QVERIFY(click("proposedTitle1"));
        control(Qt::Key_A);type("midnight current");
        QVERIFY(!item("trackTitlesAccept")->isEnabled());
        control(Qt::Key_A);type("night crossing");
        QVERIFY(click("trackTitlesAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(!item("titleInput"));
        capture("titles-studio-approved");
        QVERIFY(click("generate"));
        QTRY_COMPARE(last("generate")["count"].toInt(),3);
        const auto titles=last("generate")["titles"].toList();
        QCOMPARE(titles.size(),3);
        QCOMPARE(titles.at(0).toString(),names[0]);
        QCOMPARE(titles.at(1).toString(),"night crossing");
        QCOMPARE(titles.at(2).toString(),names[2]);
        QVERIFY(last("generate")["recipe"].toMap()["title"].toString().isEmpty());
        backend->receive({{"event","enqueued"},{"ids",QVariantList{1,2,3}}});
        QVERIFY(click("countPlus"));
        QTRY_VERIFY(item("titleInput"));
        QVERIFY(studio->property("title").toString().isEmpty());
    }

    void renameSongsFromPlaylist(){
        QVERIFY(click("playlist0"));
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Suggest titles"));
        QTRY_VERIFY(popup("trackTitles"));
        auto request=last("local");
        QCOMPARE(request["task"].toMap()["sources"].toList().size(),2);
        const QStringList names{"Tide at Dawn","Lanterns in the Rain"};
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"titles",names}}}});
        QTRY_VERIFY(item("proposedTitle0"));
        QVERIFY(item("titleWriter")&&!item("rewriteTitles"));
        capture("title-review");
        QVERIFY(click("keepTitle1"));
        QTRY_VERIFY(!item("proposedTitle1")->isEnabled());
        QCOMPARE(item("proposedTitle1")->property("text").toString(),"Night lights");
        QVERIFY(click("trackTitlesAccept"));
        auto edit=last("edit");
        QCOMPARE(edit["ids"].toList(),QVariantList{2});
        const auto edits=edit["transform"].toMap()["titles"].toList();
        QCOMPARE(edits.size(),1);
        QCOMPARE(edits.first().toMap()["before"].toString(),"High tide");
        QCOMPARE(edits.first().toMap()["title"].toString(),"Tide at Dawn");
        backend->receive({{"event","batchEdited"},{"ids",QVariantList{2}},{"changed",1}});
        QTRY_VERIFY(!modal());
        QVERIFY(click("noticeAction"));
        QVERIFY(!last("undo").isEmpty());
    }

    void titleApiOnlySendsCheckedSongs(){
        enableCloud();
        account("openrouter");
        QVERIFY(click("playlist0"));
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Suggest titles"));
        QTRY_VERIFY(popup("trackTitles"));
        const auto offline=last("local");
        const auto inputs=offline["task"].toMap()["sources"].toList();
        QCOMPARE(inputs.size(),2);
        QVERIFY(offline["task"].toMap()["writer"].toString().isEmpty());
        const QStringList initial{"Tide at Dawn","Lanterns in the Rain"};
        backend->receive({{"event","localResult"},{"token",offline["token"]},{"value",QVariantMap{{"titles",initial}}}});
        QTRY_VERIFY(item("keepTitle1"));
        QVERIFY(click("keepTitle1"));
        QVERIFY(click("titleWriter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("OpenRouter"));
        QTRY_VERIFY(!popup("options"));
        QCOMPARE(last("local")["token"],offline["token"]);
        QTRY_COMPARE(item("rewriteTitles")->property("text").toString(),"Send to OpenRouter");
        QVERIFY(click("rewriteTitles"));
        const auto remote=last("local");
        const auto task=remote["task"].toMap();
        QCOMPARE(task["writer"].toString(),"openrouter");
        QVERIFY(task["allow_cloud"].toBool());
        QCOMPARE(task["sources"].toList(),QVariantList{inputs.first()});
        QCOMPARE(task["remote"].toString(),"openrouter/free");
        backend->receive({{"event","localResult"},{"token",remote["token"]},{"value",QVariantMap{{"titles",QStringList{"Salt Water"}}}}});
        QTRY_COMPARE(item("proposedTitle0")->property("text").toString(),"Salt Water");
        QCOMPARE(item("proposedTitle1")->property("text").toString(),"Night lights");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(last("edit").isEmpty());
        auto *dialog=window->findChild<QObject *>("trackTitles");
        QCOMPARE(dialog->property("preference").toString(),"auto");
    }

    void cancelTitleWriter(){
        window->resize(600,440);
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Llama 3.2 3B"},{"id","llama-3.2-3b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        item("studio")->setProperty("prompt","rain");
        item("studio")->setProperty("title","My spelling");
        QTest::qWait(80);
        QVERIFY(click("studioTitles"));
        QTRY_VERIFY(popup("trackTitles"));
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",QVariantMap{{"titles",QStringList{"Rain"}}}}});
        QTRY_VERIFY(item("rewriteTitles")&&item("rewriteTitles")->isEnabled());
        capture("titles-compact");
        QVERIFY(click("rewriteTitles"));
        const auto token=last("local")["token"];
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(last("stopLocal")["token"],token);
        backend->receive({{"event","localResult"},{"token",token},{"value",QVariantMap{{"titles",QStringList{"Late answer"}}}}});
        QCOMPARE(item("studio")->property("title").toString(),"My spelling");
        QVERIFY(last("generate").isEmpty()&&last("edit").isEmpty());
    }

    void automaticTitlesAndLocalFallback(){
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Gemma 4 E4B"},{"id","gemma-4-e4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        auto *studio=item("studio");
        studio->setProperty("prompt","The last train through the woods at dawn");
        QVERIFY(click("countPlus"));
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        auto request=last("local");
        const auto task=request["task"].toMap();
        QCOMPARE(task["kind"].toString(),"titles");
        QCOMPARE(task["writer"].toString(),"qwen3-4b");
        QCOMPARE(task["sources"].toList().size(),2);
        QVERIFY(!task.contains("allow_cloud")&&!task.contains("remote"));
        QVERIFY(last("generate").isEmpty());
        const QStringList titles{"Forest Line","First Light"};
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"titles",titles}}}});
        QTRY_COMPARE(last("generate")["titles"].toStringList(),titles);
        QVERIFY(last("generate")["recipe"].toMap()["title"].toString().isEmpty());
        backend->receive({{"event","enqueued"},{"ids",QVariantList{1,2}}});
        QTRY_VERIFY(!modal());
        studio->setProperty("title","Night service");
        QVERIFY(click("generate"));
        QTRY_COMPARE(last("generate")["recipe"].toMap()["title"].toString(),"Night service");
        QCOMPARE(last("local")["token"],request["token"]);
        backend->receive({{"event","enqueued"},{"ids",QVariantList{3,4}}});
        studio->setProperty("title","");
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(last("local")["token"]!=request["token"]);
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"error","Model already in use"}});
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(last("generate")["recipe"].toMap()["title"].toString().isEmpty());
        QVERIFY(!last("generate").contains("titles"));
        QVERIFY(!last("generate").contains("allow_cloud"));
    }

    void installTitleWriterOnDemand(){
        QVariantMap qwen{{"name","Qwen3 4B"},{"provider","Qwen"},{"id","qwen3-4b"},{"ready",false},{"titles",true},
                        {"downloadBytes",2497280256LL},{"license","Example license"},{"url","https://huggingface.co/"}};
        auto publish=[&](){
            status["podcast"]=QVariantMap{{"localWriters",QVariantList{qwen}}};
            receive("status",status);
        };
        publish();
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("titleSettings"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(click("titleWriter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Qwen3 4B"));
        QTRY_VERIFY(!popup("options"));
        QTRY_COMPARE(item("trackTitlesAccept")->property("text").toString(),"Set up");
        capture("title-setup");
        QVERIFY(click("trackTitlesAccept"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!last("local").isEmpty());
        auto call=last("local");
        const auto setup=call["task"].toMap()["request"].toMap();
        QCOMPARE(setup["action"].toString(),"installWriter");
        QCOMPARE(setup["model"].toString(),"qwen3-4b");
        QTRY_COMPARE(window->property("dialogDepth").toInt(),2);
        QVERIFY(!item("trackTitlesAccept")->isEnabled());
        backend->receive({{"event","localResult"},{"token",call["token"]},{"value",QVariantMap{}}});
        qwen["ready"]=true;
        publish();
        QTRY_COMPARE(item("trackTitlesAccept")->property("text").toString(),"Use writer");
        QVERIFY(click("trackTitlesAccept"));
        QTRY_COMPARE(last("draft")["value"].toMap()["titleWriter"].toMap()["writer"].toString(),"qwen3-4b");
        QVERIFY(last("generate").isEmpty()&&last("podcastDraft").isEmpty());
    }

    void chooseLocalTitleWriter(){
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Gemma 4 E4B"},{"id","gemma-4-e4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("titleSettings"));
        QTRY_VERIFY(popup("trackTitles"));
        capture("title-settings");
        QVERIFY(click("titleWriter"));
        QTRY_VERIFY(popup("options"));
        capture("title-choices");
        QVERIFY(clickOption("Gemma 4 E4B"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("trackTitlesAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTRY_COMPARE(last("draft")["value"].toMap()["titleWriter"].toMap()["writer"].toString(),"gemma-4-e4b");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        item("studio")->setProperty("prompt","Train whistle at dawn");
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        const auto request=last("local");
        QCOMPARE(request["task"].toMap()["writer"].toString(),"gemma-4-e4b");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(last("stopLocal")["token"],request["token"]);
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"titles",QStringList{"Late"}}}}});
        QVERIFY(last("generate").isEmpty());
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        const auto inFlight=last("local")["token"];
        QVERIFY(click("trackTitlesExtra"));
        QCOMPARE(last("stopLocal")["token"],inFlight);
        backend->receive({{"event","localResult"},{"token",inFlight},{"value",QVariantMap{{"titles",QStringList{"Already sent"}}}}});
        backend->receive({{"event","mediaFinished"},{"token",request["token"]}});
        QVERIFY(last("generate").isEmpty());
        backend->receive({{"event","mediaFinished"},{"token",inFlight}});
        QTRY_VERIFY(!modal());
        QVERIFY(!last("generate").isEmpty()&&!last("generate").contains("titles"));
        backend->receive({{"event","enqueued"},{"ids",QVariantList{5}}});
        receive("draft",QVariantMap{{"titleWriter",QVariantMap{{"writer","instant"}}}});
        item("studio")->setProperty("prompt","Train whistle at dawn");
        QVERIFY(click("generate"));
        QTRY_VERIFY(!last("generate").isEmpty());
        QCOMPARE(last("local")["token"],inFlight);
        QVERIFY(!last("generate").contains("titles"));
    }

    void chooseRemoteTitleWriter(){
        status["writer"]="prior/prompt-writer";
        enableCloud();
        account("openrouter");
        const auto musicModel=item("studio")->property("modelId").toString();
        auto *assist=window->findChild<QObject *>("assistDialog");
        QCOMPARE(assist->property("writer").toString(),"prior/prompt-writer");
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("titleSettings"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(click("titleWriter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("OpenRouter"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("chooseTitleModel"));
        QTRY_VERIFY(popup("routerPicker"));
        backend->receive({{"event","routerModels"},{"models",QVariantList{
            QVariantMap{{"id","google/gemini-2.5-flash-lite"},{"name","Gemini 2.5 Flash Lite"},{"input",0.1},{"output",0.4},{"free",false}}}}});
        QVERIFY(click("routerQuery"));
        type("google/gemini-2.5-flash-lite");
        QVERIFY(click("routerPickerAccept"));
        // The closing picker still owns the mouse until its exit animation finishes.
        QTRY_COMPARE(window->property("dialogDepth").toInt(),2);
        QTRY_COMPARE(item("chooseTitleModel")->property("text").toString(),"google/gemini-2.5-flash-lite");
        capture("title-api");
        QVERIFY(click("trackTitlesAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        const auto saved=last("draft")["value"].toMap();
        QCOMPARE(saved["titleWriter"].toMap()["writer"].toString(),"openrouter");
        QCOMPARE(saved["titleWriter"].toMap()["model"].toString(),"google/gemini-2.5-flash-lite");
        QCOMPARE(assist->property("writer").toString(),"prior/prompt-writer");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        receive("draft",saved);
        item("studio")->setProperty("prompt","Whistle over the tracks");
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(last("local").isEmpty()&&last("generate").isEmpty());
        capture("title-consent");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(last("local").isEmpty()&&last("generate").isEmpty());
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(click("trackTitlesAccept"));
        const auto request=last("local");
        const auto task=request["task"].toMap();
        QCOMPARE(task["writer"].toString(),"openrouter");
        QCOMPARE(task["remote"].toString(),"google/gemini-2.5-flash-lite");
        QVERIFY(task["allow_cloud"].toBool());
        QVERIFY(!task.contains("recipe")&&!task.contains("reference"));
        const auto material=task["sources"].toList().first().toMap();
        QCOMPARE(material.size(),3);
        QCOMPARE(material["prompt"].toString(),"Whistle over the tracks");
        QVERIFY(last("generate").isEmpty());
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{{"titles",QStringList{"Night Crossing"}}}}});
        QTRY_COMPARE(last("generate")["titles"].toStringList(),QStringList{"Night Crossing"});
        QCOMPARE(last("generate")["recipe"].toMap()["model"].toString(),musicModel);
        QVERIFY(!last("generate").contains("allow_cloud"));
        QCOMPARE(assist->property("writer").toString(),"prior/prompt-writer");
        backend->receive({{"event","enqueued"},{"ids",QVariantList{7}}});
        QTRY_VERIFY(!modal());
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("trackTitles"));
        QVERIFY(click("trackTitlesAccept"));
        QVERIFY(last("local")["token"]!=request["token"]);
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"error","Not enough credits"}});
        QTRY_VERIFY(!item("trackTitlesAccept"));
        QVERIFY(click("trackTitlesExtra"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(!last("generate").contains("titles"));
    }

    void djTitlesAfterReview(){
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        QVERIFY(click("newDjSet"));
        QTRY_VERIFY(popup("djSetDialog"));
        QVERIFY(click("setIdeaInput"));
        type("a summer jazz session");
        QTRY_COMPARE(last("planSet")["brief"].toMap()["prompt"].toString(),"a summer jazz session");
        const auto request=last("planSet");
        auto b=request["brief"].toMap();
        b["bpm"]=120;b["minutes"]=2;b["crossfade"]=13;b["title"]="At the Pier";
        b["intro"]="Brushed drums";
        QVariantList parts;
        for(int n=0;n<3;n++){
            QVariantMap r{{"title",QString("Cue %1").arg(n)},{"seconds",n<2?49:48},{"model","flash"},
                {"prompt","Jazz by the water"},{"key","C major"}};
            parts<<QVariantMap{{"recipe",r},{"energy",60},{"start",n*36},{"section",n==0?"intro":n==1?"middle":"ending"},
                   {"arrangement","a warm pulse"}};
        }
        backend->receive({{"event","setPlan"},{"token",request["token"]},{"plan",QVariantMap{
            {"brief",b},{"parts",parts},{"source_seconds",146},{"seconds",120}
        }}});
        QTRY_VERIFY(item("djSetDialogAccept")->isEnabled());
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(popup("trackTitles"));
        const auto write=last("local");
        const auto sources=write["task"].toMap()["sources"].toList();
        QCOMPARE(sources.size(),3);
        QCOMPARE(sources.first().toMap()["section"].toString(),"intro");
        QCOMPARE(sources.first().toMap()["note"].toString(),"Brushed drums");
        QCOMPARE(sources.last().toMap()["section"].toString(),"ending");
        QCOMPARE(sources.last().toMap()["arrangement"].toString(),"a warm pulse");
        const QStringList titles{"Driftwood","On the Tide","Last Ferry"};
        backend->receive({{"event","localResult"},{"token",write["token"]},{"value",QVariantMap{{"titles",titles}}}});
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTRY_VERIFY(item("editSetPart0"));
        QVERIFY(click("djSetDialogExtra"));
        QTRY_VERIFY(item("setIdeaInput"));
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(item("editSetPart0"));
        QCOMPARE(last("local")["token"],write["token"]);
        QVERIFY(click("djSetDialogAccept"));
        QTRY_VERIFY(!last("generateSet").isEmpty());
        const auto ideas=last("generateSet")["brief"].toMap()["ideas"].toList();
        QCOMPARE(ideas.size(),3);
        for(int i=0;i<3;++i){
            QCOMPARE(ideas[i].toMap()["title"].toString(),titles[i]);
            QCOMPARE(ideas[i].toMap()["arrangement"].toString(),"a warm pulse");
        }
    }

    void generateBatch() {
        QVERIFY(click("titleInput"));
        type("harbor");
        QTest::keyClick(window, Qt::Key_Return);
        type("quiet summer rain");
        QVERIFY(click("countPlus"));
        QVERIFY(click("countPlus"));
        QCOMPARE(item("studio")->property("count").toInt(), 3);
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        capture("models");
        QVERIFY(click("choice2"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QCOMPARE(item("studio")->property("modelId").toString(), "xl-sft");
        QVERIFY(click("modelSettings"));
        QTRY_VERIFY(popup("tuningDialog"));
        QVERIFY(click("stepsMinus"));
        QVERIFY(click("temperaturePlus"));
        QVERIFY(click("saveTuning"));
        capture("tune");
        QVERIFY(click("tuningDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(last("tuning").isEmpty());
        QVERIFY(click("details"));
        QTRY_VERIFY(popup("detailsDialog"));
        QVERIFY(click("bpmField"));
        type("135");
        QVERIFY(click("seedField"));
        type("123");
        QVERIFY(click("secondsPlus"));
        QVERIFY(click("destination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QTRY_VERIFY(!window->findChild<QObject *>("options")->property("visible").toBool());
        capture("pickDestination");
        QVERIFY(click("detailsDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(click("lyrics"));
        QTRY_VERIFY(popup("lyricsDialog"));
        QVERIFY(click("withVocals"));
        type("daylight on the water");
        capture("vocals");
        QVERIFY(click("lyricsDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(click("promptInput"));
        control(Qt::Key_Return);
        QTRY_VERIFY(!last("generate").isEmpty());
        const auto msg = last("generate");
        QCOMPARE(msg.value("count").toInt(), 3);
        QCOMPARE(msg.value("playlist").toInt(), 7);
        const auto r = msg.value("recipe").toMap();
        QCOMPARE(r.value("model").toString(), "xl-sft");
        QCOMPARE(r.value("title").toString(), "harbor");
        QCOMPARE(r.value("prompt").toString(), "quiet summer rain");
        QCOMPARE(r.value("bpm").toInt(), 135);
        QCOMPARE(r.value("seed").toInt(), 123);
        QVERIFY(r.value("same_seed").toBool());
        QCOMPARE(r.value("seconds").toInt(), 125);
        QCOMPARE(r.value("instrumental").toBool(), false);
        QCOMPARE(r.value("lyrics").toString(), "daylight on the water");
        QCOMPARE(r.value("settings").toMap().value("steps").toInt(), 49);
        QCOMPARE(r.value("settings").toMap().value("temperature").toDouble(), 1.05);
        backend->receive({{"event","enqueued"},{"ids",QVariantList{51,52,53}}});
        QTRY_VERIFY(!item("studio")->property("submitting").toBool());
    }

    void chooseLocalReferenceFromCloudOnlyPicker() {
        const auto catalog = status["models"].toList();
        status["models"]=QVariantList{catalog.first()};
        enableCloud();
        control(Qt::Key_R);
        QTRY_VERIFY(popup("referenceDialog"));
        auto *dialog=window->findChild<QObject *>("referenceDialog");
        QCOMPARE(dialog->property("modelId").toString(),"lyria-4");
        QVERIFY(click("refTrack0"));
        capture("referenceCloudOnly");
        QVERIFY(click("referenceModels"));
        QTRY_VERIFY(popup("settingsDialog"));
        QCOMPARE(item("modelSearch")->property("text").toString(),"ACE-Step");
        status["models"]=catalog;
        receive("status",status);
        QTRY_VERIFY(item("useturbo") && item("useturbo")->x()>item("useturbo")->width());
        QVERIFY(!item("enableflash"));
        capture("referenceModels");
        QVERIFY(click("useturbo"));
        QTRY_COMPARE(dialog->property("modelId").toString(),"turbo");
        QCOMPARE(item("studio")->property("modelId").toString(),"flash");
        QVERIFY(click("settingsDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(!item("referenceModels"));
        QVERIFY(click("referenceDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(item("studio")->property("modelId").toString(),"turbo");
        QCOMPARE(item("studio")->property("reference").toMap().value("path").toString(),sample);
        QVERIFY(last("generate").isEmpty());
    }

    void sectionSetupPreservesDraftAndSelection() {
        const auto catalog = status["models"].toList();
        status["models"]=QVariantList{catalog.first()};
        receive("status",status);
        QTest::keyClick(window,Qt::Key_T,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("changeDialog"));
        auto *dialog=window->findChild<QObject *>("changeDialog");
        QVERIFY(click("replaceMode"));
        QVERIFY(click("changeWave",.25));
        const auto start=dialog->property("start");
        QVERIFY(click("changeDialogAccept"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(!item("enableflash"));
        status["models"]=catalog;
        receive("status",status);
        QTRY_COMPARE(dialog->property("modelId").toString(),"turbo");
        QTRY_VERIFY(item("usexl-sft") && item("usexl-sft")->x()>item("usexl-sft")->width());
        QVERIFY(click("usexl-sft"));
        QTRY_COMPARE(dialog->property("modelId").toString(),"xl-sft");
        QVERIFY(click("settingsDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(dialog->property("start"),start);
        QCOMPARE(item("studio")->property("modelId").toString(),"flash");
        QVERIFY(click("changeDialogAccept"));
        const auto result=last("generate").value("recipe").toMap();
        QCOMPARE(result["model"].toString(),"xl-sft");
        QCOMPARE(result["change"].toMap()["mode"].toString(),"replace");
    }

    void previewAndUseReference() {
        control(Qt::Key_R);
        QTRY_VERIFY(popup("referenceDialog"));
        QVERIFY(click("refTrack0"));
        QVERIFY(click("excerpt"));
        QVERIFY(click("referenceStartPlus"));
        capture("excerpt");
        QVERIFY(click("previewReference"));
        auto *preview = window->findChild<QObject *>("referenceDialog");
        QTRY_VERIFY(preview->property("sound").value<QObject *>());
        auto *sound = preview->property("sound").value<QObject *>();
        QTRY_VERIFY(sound->property("playing").toBool());
        QTRY_VERIFY(sound->property("position").toDouble() > 1.0);
        QVERIFY(click("refWave", 0.40));
        QTRY_COMPARE(preview->property("offset").toInt(), 25);
        QTRY_VERIFY(sound->property("position").toDouble() >= 25.0);
        QVERIFY(click("referenceDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QCOMPARE(item("studio")->property("modelId").toString(), "turbo");
        type("mellow bells");
        QVERIFY(click("generate"));
        const auto r = last("generate").value("recipe").toMap();
        QCOMPARE(r.value("prompt").toString(), "mellow bells");
        QCOMPARE(r.value("reference").toMap().value("path").toString(), sample);
        QCOMPARE(r.value("reference").toMap().value("offset").toInt(), 25);
        QCOMPARE(r.value("settings").toMap().value("steps").toInt(), 8);
        QVERIFY(last("played").isEmpty()); // Preview does not change listening history.
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        // Flash cannot use this reference. Check its actual disabled state
        // and send a pointer event at the row, which click() refuses to do.
        auto *menu = window->findChild<QObject *>("options");
        const auto choices = menu->property("choices").value<QJSValue>();
        QCOMPARE(choices.property(0).property("key").toString(), "flash");
        QTRY_VERIFY(item("choice0") && !item("choice0")->isEnabled());
        auto *flash = item("choice0");
        const auto point = flash->mapToScene(flash->boundingRect().center()).toPoint();
        QVERIFY(QRect(QPoint(), window->size()).contains(point));
        QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(popup("options"));
        QCOMPARE(item("studio")->property("modelId").toString(), "turbo");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(click("reference"));
        QTRY_VERIFY(popup("referenceDialog"));
        QVERIFY(click("pickReference"));
        QVERIFY(!picker.multi);
        emit picker.openSelected({QUrl::fromLocalFile(sample)});
        QCOMPARE(last("analyze").value("path").toString(), sample);
    }

    void playbackControlsStayPut() {
        auto *player=item("player");
        QVERIFY(player);
        auto bounds=[](QQuickItem *control) {
            // Text's boundingRect covers its glyphs, not its layout slot.
            return control->mapRectToScene(QRectF(QPointF(),control->size()));
        };
        QVERIFY(click("track0Play"));
        QTRY_VERIFY(playing());
        auto *play=item("play"), *wave=item("timeline"), *clock=item("playerElapsed");
        QVERIFY(play&&wave&&clock);
        const auto playRect=bounds(play), waveRect=bounds(wave);
        const auto start=clock->property("text").toString();
        QTRY_VERIFY(clock->property("text").toString()!=start);
        QCOMPARE(bounds(play),playRect);
        QCOMPARE(bounds(wave),waveRect);
        QVERIFY(wave->property("progress").toDouble()>0);
        QVERIFY(click("play"));
        QTRY_VERIFY(!playing());
        auto *sound=player->property("sound").value<QObject *>();
        QVERIFY(sound);
        // Walk the paused cursor deterministically, including hour-long DJ sets.
        // No decoder or audio device has to seek past the end of the fixture.
        const auto pcm=sound->property("pcm");
        QVERIFY(sound->setProperty("pcm",true));
        auto check=[&](const QStringList &controls,int duration) {
            QVERIFY(sound->setProperty("offset",0.));
            QTest::qWait(80);
            QMap<QString,QRectF> baseline;
            const auto clockEdge=clock->boundingRect().right();
            for(const int second:{0,1,8,11,28,59,60,599,600,3599,3600,3971}){
                if(second>=duration)break;
                QVERIFY(sound->setProperty("offset",double(second)));
                QTest::qWait(30);
                QCOMPARE(player->property("position").toDouble(),double(second));
                if(clock->isVisible()){
                    QVERIFY(!clock->property("truncated").toBool());
                    QCOMPARE(clock->boundingRect().right(),clockEdge);
                    if(second==1||second==600||second==3600)
                        capture(QString("transport-%1-%2").arg(window->width()).arg(second));
                }
                for(const auto &name:controls){
                    auto *control=item(name);
                    QVERIFY2(control,qPrintable(name));
                    const auto rect=bounds(control);
                    if(!second)baseline.insert(name,rect);
                    if(baseline[name]!=rect)
                        qInfo()<<"Moved at"<<second<<window->width()<<name<<baseline[name]<<rect;
                    QCOMPARE(rect,baseline[name]);
                }
            }
        };
        for(const auto &[width,duration]:{std::pair{1420,62},std::pair{980,650},std::pair{760,5400}}){
            auto songs=tracks["tracks"].toList();
            auto first=songs[0].toMap();
            first["duration"]=duration;
            songs[0]=first;
            tracks["tracks"]=songs;
            receive("library",tracks);
            window->resize(width,800);
            check({"previous","play","next","playerElapsed","timeline","playerEq"},duration);
        }
        QTest::keyClick(window,Qt::Key_F11);
        QTRY_VERIFY(item("stageWave"));
        check({"stagePlay","stageWave"},5400);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(item("player"));
        QVERIFY(sound->setProperty("offset",0.));
        QVERIFY(sound->setProperty("pcm",pcm));
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("partyWave")&&playing());
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!playing());
        QVERIFY(sound->setProperty("pcm",true));
        check({"partyPlay","partyWave"},5400);
    }

    void playbackFollowsPlaylistAndSurvivesNavigation() {
        QVERIFY(click("playlist0"));
        page("playlist");
        QTRY_COMPARE(item("trackList")->property("count").toInt(), 2);
        QCOMPARE(item("nowTitle")->property("text").toString(), "High tide");
        QVERIFY(click("playAll"));
        QTRY_VERIFY(playing());
        QCOMPARE(last("played").value("id").toInt(), 2);
        QCOMPARE(item("player")->property("volume").toDouble(), 0.0);
        QVERIFY(click("timeline", 0.55));
        QTRY_VERIFY(item("player")->property("position").toDouble() > 33);
        QVERIFY(click("play"));
        QTRY_VERIFY(!playing());
        control(Qt::Key_1);
        page("studio");
        QCOMPARE(item("nowTitle")->property("text").toString(), "High tide");
        QTest::keyClick(window, Qt::Key_Space);
        QTRY_VERIFY(playing());
        QTest::keyClick(window, Qt::Key_Left);
        QTRY_VERIFY(item("player")->property("position").toDouble() < 28);
        QVERIFY(click("next"));
        QTRY_COMPARE(last("played").value("id").toInt(), 1);
        QVERIFY(click("previous"));
        QTRY_COMPARE(last("played").value("id").toInt(), 2);
        QVERIFY(click("shuffle"));
        QVERIFY(item("player")->property("shuffle").toBool());
        QVERIFY(click("repeat"));
        QCOMPARE(item("player")->property("repeatMode").toInt(), 1);
        QVERIFY(click("track3Wave", 0.5));
        QTRY_COMPARE(last("played").value("id").toInt(), 4);
        QTRY_VERIFY(item("player")->property("position").toDouble() > 29);
        capture("playing");
        QVERIFY(click("track3Play"));
        QTRY_VERIFY(!playing());
    }

    void editSearchAndExport() {
        QVERIFY(click("track0Heart"));
        auto cmd = last("edit");
        QCOMPARE(cmd.value("id").toInt(), 1);
        QVERIFY(cmd.value("fields").toMap().value("favorite").toBool());
        control(Qt::Key_Z);
        QVERIFY(!last("undo").isEmpty());
        QVERIFY(click("track0More"));
        QTRY_VERIFY(popup("options"));
        capture("trackMenu");
        QVERIFY(click("choice1"));
        QTRY_VERIFY(popup("editor"));
        // The outgoing menu must finish restoring focus before typing starts.
        auto *options = window->findChild<QObject *>("options");
        QVERIFY(options && !options->property("visible").toBool());
        QVERIFY(item("editTitle")->hasActiveFocus());
        type("slow days");
        QCOMPARE(item("editTitle")->property("text").toString(), "slow days");
        QVERIFY(click("editArtist"));
        QVERIFY(item("editArtist")->hasActiveFocus());
        control(Qt::Key_A);
        type("silver moon");
        QCOMPARE(item("editArtist")->property("text").toString(), "silver moon");
        QVERIFY(click("editorAccept"));
        cmd = last("edit");
        QCOMPARE(cmd.value("id").toInt(), 1);
        QCOMPARE(cmd.value("fields").toMap().value("title").toString(), "slow days");
        QCOMPARE(cmd.value("fields").toMap().value("artist").toString(), "silver moon");
        backend->receive({{"event", "edited"}, {"id", 1}, {"fields", cmd.value("fields")}});
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        control(Qt::Key_E);
        QTRY_VERIFY(popup("exportDialog"));
        QVERIFY(click("formatmp3"));
        QVERIFY(click("exportDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(picker.saved.fileName().endsWith(".mp3"));
        emit picker.exportSelected(QUrl::fromLocalFile(temp.filePath("export")));
        QCOMPARE(last("export").value("path").toString(), temp.filePath("export.mp3"));
        control(Qt::Key_K);
        page("all");
        type("night warm");
        QTRY_COMPARE(item("trackList")->property("count").toInt(), 2);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_COMPARE(item("trackList")->property("count").toInt(), 6);
        QVERIFY(click("genreFilter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QTRY_COMPARE(item("trackList")->property("count").toInt(), 3);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        control(Qt::Key_G);
        QTRY_VERIFY(item("tile0"));
        QVERIFY(click("navFavorites"));
        QTRY_COMPARE(item("trackGrid")->property("count").toInt(), 1);
        QVERIFY(click("import"));
        QVERIFY(picker.multi);
        emit picker.openSelected({QUrl::fromLocalFile(sample)});
        QCOMPARE(last("import").value("paths").toList().first().toString(), sample);
    }

    void playlistGenerationDestination() {
        auto lists=tracks["playlists"].toList();
        lists<<QVariantMap{{"id",11},{"name","After Hours"},{"members",QVariantList{3,4,5,6}}}
             <<QVariantMap{{"id",23},{"name","Top rated"},{"rule",QVariantMap{{"rating",4}}},{"members",QVariantList{2}}};
        tracks["playlists"]=lists;
        receive("library",tracks);
        QVERIFY(click("playlist0"));
        page("playlist");
        QVERIFY(item("playlist0")->property("destination").toBool());
        QVERIFY(click("newTrack"));
        QVERIFY(click("promptInput"));
        type("warm keys and brushed drums");
        QVERIFY(click("countPlus"));
        QCOMPARE(item("trackDestination")->property("text").toString(),"Morning");
        capture("playlistStudio");
        control(Qt::Key_Return);
        const auto first=last("generate");
        QCOMPARE(first.value("playlist").toInt(),7);
        QCOMPARE(first.value("count").toInt(),2);
        QVERIFY(click("playlist1"));
        QCOMPARE(window->property("playlistId").toInt(),11);
        QCOMPARE(item("trackDestination")->property("text").toString(),"After Hours");
        backend->receive({{"event","enqueued"},{"ids",QVariantList{9,10}}});
        QVERIFY(click("generate"));
        QCOMPARE(last("generate").value("playlist").toInt(),11);
        QCOMPARE(last("generate").value("recipe"),first.value("recipe"));
        backend->receive({{"event","enqueued"},{"ids",QVariantList{11,12}}});
        QVERIFY(click("playlist2"));
        QVERIFY(!item("studio"));
        QVERIFY(click("navStudio"));
        QCOMPARE(item("trackDestination")->property("value").toInt(),11);
        QVERIFY(click("resetDraft"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(item("trackDestination")->property("value").toInt(),11);
        QVERIFY(click("trackDestination"));
        QTRY_VERIFY(popup("options"));
        capture("playlistChoice");
        QVERIFY(click("choice1"));
        QTRY_COMPARE(item("trackDestination")->property("value").toInt(),7);
        QTRY_COMPARE(last("draft").value("value").toMap().value("destination").toInt(),7);
        const auto saved=last("draft").value("value").toMap();
        QVERIFY(click("trackDestination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QTRY_COMPARE(item("trackDestination")->property("value").toInt(),0);
        QVERIFY(click("inspire"));
        QVERIFY(click("generate"));
        QVERIFY(last("generate").value("playlist").isNull());
        receive("draft",saved);
        QCOMPARE(item("trackDestination")->property("text").toString(),"Morning");
        lists.removeFirst();
        tracks["playlists"]=lists;
        receive("library",tracks);
        QTRY_COMPARE(item("trackDestination")->property("value").toInt(),0);
    }

    void createPlaylistWhileComposing() {
        QVERIFY(click("promptInput"));
        type("cello and a quiet pulse");
        QVERIFY(click("trackDestination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice3"));
        QTRY_VERIFY(popup("nameDialog"));
        type("nocturnes");
        QVERIFY(click("nameDialogAccept"));
        auto lists=tracks["playlists"].toList();
        lists<<QVariantMap{{"id",12},{"name","nocturnes"},{"members",QVariantList{}}};
        tracks["playlists"]=lists;
        receive("library",tracks);
        backend->receive({{"event","playlistSaved"},{"id",12}});
        QTRY_VERIFY(!modal());
        page("studio");
        QCOMPARE(item("trackDestination")->property("text").toString(),"nocturnes");
        QVERIFY(click("playlist1"));
        page("playlist");
        QVERIFY(item("studio"));
        QCOMPARE(item("promptInput")->property("text").toString(),"cello and a quiet pulse");
        capture("playlistEmpty");
        QVERIFY(click("generate"));
        QCOMPARE(last("generate").value("playlist").toInt(),12);
        backend->receive({{"event","enqueued"},{"ids",QVariantList{1}}});
        QVERIFY(click("trackDestination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QTRY_COMPARE(window->property("playlistId").toInt(),7);
        QVERIFY(item("studio"));
        QVERIFY(click("newTrack"));
        QVERIFY(!item("studio"));
        control(Qt::Key_N);
        QTRY_VERIFY(item("studio"));
        QTest::qWait(60); // Let the parent layout place the reopened composer.
        QVERIFY(click("trackDestination"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        page("studio");
        QCOMPARE(item("trackDestination")->property("value").toInt(),0);
    }

    void mediaSelectionAndEdit() {
        QVERIFY(click("navMedia"));
        page("media");
        QTRY_VERIFY(item("mediaRow0"));
        capture("media");
        QVERIFY(click("mediaCheck0"));
        QVERIFY(click("mediaCheck1"));
        QTRY_COMPARE(item("mediaManager")->property("selected").toList(),QVariantList({1,2}));
        capture("mediaSelection");
        QVERIFY(click("mediaEdit"));
        QTRY_VERIFY(popup("mediaEditor"));
        QVERIFY(!item("mediaEditorAccept")->isEnabled());
        QVERIFY(click("bulkTitle"));
        type("sun ");
        QVERIFY(click("insertNumber"));
        type(" ");
        QVERIFY(click("insertTitle"));
        QTRY_COMPARE(item("bulkSample0")->property("text").toString(),"sun 01 Night lights");
        QVERIFY(click("bulkStartPlus"));
        QTRY_COMPARE(item("bulkSample1")->property("text").toString(),"sun 03 High tide");
        QVERIFY(click("bulkartist"));
        type("summer");
        QVERIFY(click("bulktags"));
        type("cool");
        capture("mediaBulk");
        QVERIFY(click("mediaEditorAccept"));
        auto edit=last("edit");
        QCOMPARE(edit.value("ids").toList(),QVariantList({1,2}));
        const auto changed=edit.value("fields").toMap();
        QCOMPARE(changed.size(),2);
        QCOMPARE(changed.value("artist").toString(),"summer");
        QCOMPARE(changed.value("tags").toString(),"cool");
        QCOMPARE(edit.value("transform").toMap().value("first").toInt(),2);
        QCOMPARE(edit.value("transform").toMap().value("append_tags").toBool(),true);
        backend->receive({{"event","batchEdited"},{"ids",edit.value("ids")},{"fields",changed}});
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(item("mediaUndo"));
        QVERIFY(click("mediaUndo"));
        QVERIFY(!last("undo").isEmpty());
        QVERIFY(click("mediaRow1"));
        QTest::keyClick(window,Qt::Key_F2);
        QTRY_VERIFY(popup("editor"));
        QCOMPARE(item("editTitle")->property("text").toString(),"High tide");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("mediaPlay1"));
        QTRY_VERIFY(playing());
    }

    void mediaFilterAndRange() {
        control(Qt::Key_8);
        page("media");
        QTRY_VERIFY(item("mediaCheck3"));
        QVERIFY(click("mediaCheck0"));
        auto *lastCheck=item("mediaCheck3");
        QTest::mouseClick(window,Qt::LeftButton,Qt::ShiftModifier,lastCheck->mapToScene(QPointF(12,12)).toPoint());
        QTRY_COMPARE(item("mediaManager")->property("selected").toList(),QVariantList({1,2,3,4}));
        QVERIFY(click("mediaPlaylist"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1")); // Not yet filed in a playlist
        QTRY_COMPARE(item("mediaManager")->property("selected").toList(),QVariantList({3,4}));
        control(Qt::Key_A);
        QTRY_COMPARE(item("mediaManager")->property("selected").toList(),QVariantList({3,4,5,6}));
        QVERIFY(click("mediaSorttitle"));
        QTRY_COMPARE(item("mediaManager")->property("selected").toList(),QVariantList({3,5,4,6}));
        QVERIFY(click("mediaLists"));
        QTRY_VERIFY(popup("addDialog"));
        QVERIFY(click("addTo7"));
        QCOMPARE(last("membership").value("ids").toList(),QVariantList({3,5,4,6}));
        QVERIFY(click("addDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("clearMediaFilters"));
        QVERIFY(click("search"));
        type("morning");
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(item("mediaCount")->property("text").toString(),"2 tracks");
        QVERIFY(click("mediaSelectAll"));
        QVERIFY(click("mediaTrash"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QCOMPARE(last("edit").value("ids").toList(),QVariantList({1,2}));
        QVERIFY(last("edit").value("fields").toMap().value("trashed").toBool());
    }

    void resizeStudioDuringRender() {
        QVariantList models;
        const auto add=[&](QString id,QString name){
            models<<QVariantMap{{"id",id},{"name",name},{"enabled",true},{"ready",true},
                {"bundled",true},{"min",10},{"max",300},{"device",QVariantMap{{"backend","Vulkan"}}}};
        };
        add("minimax-gguf","MiniMax Music 3 GGUF");
        add("gguf-turbo","ACE-Step Turbo GGUF");
        add("gguf-sft","ACE-Step SFT GGUF");
        add("gguf-xl-sft","ACE-Step XL SFT GGUF");
        add("sa3-small","Stable Audio 3 Small Music");
        add("sa3-medium","Stable Audio 3 Medium");
        status["models"]=models;
        enableCloud();
        auto draft=recipe;
        draft["model"]="sa3-medium";
        draft["seconds"]=300;
        draft["genre"]="Progressive House";
        draft["prompt"]="122 BPM. Melodic progressive house instrumental with a warm, rolling bassline, airy shakers and a glassy arpeggio.";
        receive("draft",QVariantMap{{"recipe",draft},{"destination",7},{"count",10}});
        const QVariantMap job{{"id",201},{"state","running"},{"total",72},{"number",40},
            {"stage","diffusion"},{"progress",0.61},{"recipe",draft}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",false}});
        window->resize(646,458);
        QTest::qWait(60);
        QCOMPARE(window->property("interfaceZoom").toInt(),80);
        QVERIFY(item("trackList")->height()>=4*item("track0")->height());
        QVERIFY(item("genre")->width()>=item("genre")->implicitWidth()-1);
        capture("responsive-studio");
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        backend->receive({{"event","rendered"},{"title","A finished track"},{"track",1}});
        const QList<QSize> sizes{{646,458},{1280,800},{740,580},{760,745},{1024,640},{600,440}};
        for (const auto &size:sizes) {
            window->resize(size);
            QTest::qWait(80);
            QCOMPARE(window->size(),size);
            QVERIFY(popup("options"));
            QVERIFY(!popup("notice"));
            const QRectF bounds(QPointF(),size);
            for (const auto name:{"prompt","model","count","generate","trackList","track0More","play","timeline","playerAutoDj","choice5"}) {
                auto *control=item(name);
                QVERIFY2(control,name);
                const auto rect=control->mapRectToScene(control->boundingRect());
                QVERIFY2(!rect.isEmpty() && bounds.contains(rect),name);
            }
            auto *studio=item("studio");
            auto *generate=item("generate");
            QVERIFY(studio && studio->boundingRect().contains(generate->mapRectToItem(studio,generate->boundingRect())));
            QVERIFY(item("trackList")->height()>=50);
            auto *menu=window->findChild<QObject *>("options");
            const QRectF rect(menu->property("x").toReal(),menu->property("y").toReal(),
                              menu->property("width").toReal(),menu->property("height").toReal());
            QVERIFY(bounds.contains(rect));
            QVERIFY(rect.contains(item("choice5")->mapRectToScene(item("choice5")->boundingRect())));
            capture(QString("responsive-picker-%1x%2").arg(size.width()).arg(size.height()));
        }
        QVERIFY(clickOption("Stable Audio 3 Small Music"));
        QTRY_COMPARE(item("studio")->property("modelId").toString(),"sa3-small");
        QTRY_VERIFY(popup("notice"));
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(!popup("notice"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(popup("notice"));
    }

    void studioLayoutPreference() {
        window->resize(1380,900);
        QTRY_COMPARE(window->property("layoutMode").toString(),"classic");
        QTRY_VERIFY(!window->property("rail").toBool());
        const auto normal=item("track0")->height();
        capture("layout-classic");
        control(Qt::Key_Period);
        QTRY_VERIFY(popup("appearanceDialog"));
        capture("layout-settings");
        QVERIFY(click("studioLayout"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Compact"));
        QTRY_VERIFY(window->property("rail").toBool());
        QTRY_VERIFY(item("track0")->height()<normal);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(window->property("layoutMode").toString(),"classic");
        control(Qt::Key_Period);
        QTRY_VERIFY(popup("appearanceDialog"));
        QVERIFY(click("studioLayout"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Compact"));
        QVERIFY(click("appearanceDialogAccept"));
        QTRY_VERIFY(!modal());
        const auto saved=last("draft").value("value").toMap();
        QCOMPARE(saved.value("layout").toString(),"compact");
        receive("draft",saved);
        QTRY_VERIFY(window->property("compactHeight").toBool());
        capture("layout-compact");
        receive("draft",QVariantMap{{"layout","adaptive"}});
        window->resize(880,660);
        QTRY_VERIFY(window->property("interfaceZoom").toInt()<100);
        capture("layout-adaptive");
        receive("draft",QVariantMap{{"layout","unknown"}});
        QTRY_COMPARE(window->property("layoutMode").toString(),"classic");
        QCOMPARE(window->property("interfaceZoom").toInt(),100);
    }

    void interfaceSize() {
        receive("draft",QVariantMap{{"layout","adaptive"}});
        window->resize(646,458);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),80);
        const auto height=item("track0")->height();
        control(Qt::Key_Minus);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),70);
        QTRY_VERIFY(item("track0")->height()<height);
        QCOMPARE(last("draft").value("value").toMap().value("zoom").toInt(),70);
        control(Qt::Key_Equal);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),80);
        control(Qt::Key_Period);
        QTRY_VERIFY(popup("appearanceDialog"));
        QVERIFY(click("interfaceSize"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("90%"));
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),90);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),80);
        window->resize(1380,900);
        QTest::qWait(60);
        QCOMPARE(window->property("interfaceZoom").toInt(),80);
        QTest::keyClick(window,Qt::Key_0,Qt::ControlModifier|Qt::AltModifier);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),100);
        QCOMPARE(last("draft").value("value").toMap().value("zoom").toInt(),0);
        window->resize(600,440);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),80);
        receive("draft",QVariantMap{{"zoom",85}});
        QCOMPARE(window->property("interfaceZoom").toInt(),80);
        receive("draft",QVariantMap{{"zoom",120}});
        QCOMPARE(window->property("interfaceZoom").toInt(),120);
        QTest::qWait(60);
        QVERIFY(item("studio")->boundingRect().contains(item("generate")->mapRectToItem(item("studio"),item("generate")->boundingRect())));
        QVERIFY(item("trackList")->height()>=item("track0")->height());
    }

    void zoomSkipsClosedDialogs() {
        window->resize(1380,900);
        receive("draft",QVariantMap{{"zoom",100},{"motion",false}});
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),100);
        auto *settings=window->findChild<QObject *>("settingsDialog");
        QVERIFY(settings);
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        const int closedWidth=settings->property("targetWidth").toInt();
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        control(Qt::Key_Equal);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),110);
        QCOMPARE(settings->property("targetWidth").toInt(),closedWidth);
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        const int zoomedWidth=settings->property("targetWidth").toInt();
        QVERIFY(zoomedWidth>closedWidth);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        control(Qt::Key_Minus);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),100);
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QCOMPARE(settings->property("targetWidth").toInt(),closedWidth);
    }

    void compactWorkspaceControls() {
        window->resize(600,440);
        receive("draft",QVariantMap{{"zoom",120}});
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),120);
        const auto bounds=[&](const QString &name){
            auto *part=item(name);
            return part?part->mapRectToScene(QRectF(QPointF(),part->size())):QRectF();
        };
        control(Qt::Key_8);
        page("media");
        QTRY_VERIFY(item("mediaMore0"));
        for(const auto &size:QList<QSize>{{600,440},{1380,900}}){
            window->resize(size);
            QTest::qWait(60);
            for(const auto *name:{"mediaScope","mediaKind","mediaPlaylist","mediaSource","mediaGenre",
                                  "mediaFormat","checkFiles","mediaSort","mediaMore0"}){
                const auto rect=bounds(name);
                QVERIFY2(!rect.isEmpty() && bounds("mediaManager").contains(rect),name);
            }
        }
        window->resize(600,440);
        QTest::qWait(60);
        QVERIFY(click("mediaSelectAll"));
        QVERIFY(bounds("mediaManager").contains(bounds("mediaTrash")));
        capture("compact-media");
        const QVariantMap voice{{"id","kokoro"},{"name","Kokoro"},{"voices",QStringList{"af_heart"}},{"ready",true}};
        status["podcast"]=QVariantMap{{"engines",QVariantList{voice}}};
        receive("status",status);
        control(Qt::Key_0);
        page("podcast");
        QVERIFY(click("podcastTab1"));
        QTRY_VERIFY(item("hostSpeed0"));
        for(const auto *name:{"hostName0","hostEngine0","hostVoice0","hostSpeed0"})
            QVERIFY2(bounds(name).width()>=80,name);
        QVERIFY(!bounds("hostName0").intersects(bounds("hostEngine0")));
        QVERIFY(!bounds("hostVoice0").intersects(bounds("hostSpeed0")));
        capture("compact-voices");
        window->resize(740,580);
        QTest::qWait(60);
        QVERIFY(click("podcastTab2"));
        QTRY_VERIFY(item("emptyAction") && bounds("showParts").contains(bounds("emptyAction")));
        capture("compact-show-order");
    }

    void compactQueueWithCovers() {
        window->resize(600,440);
        receive("draft",QVariantMap{{"zoom",120}});
        QVariantMap job{{"id",201},{"state","running"},{"recipe",recipe},{"stage","planning"},{"progress",0.2}};
        QVariantMap cover{{"model","flux"},{"track",2},{"stage","queued"},{"count",2}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"cover",cover}});
        control(Qt::Key_3);
        page("queue");
        const QVariantMap worker{{"model","flash"},{"pid",48912},{"ram",1234567},{"vram",1234567}};
        receive("resources",QVariantMap{{"workers",QVariantList{worker,worker,worker,worker}}});
        QTRY_VERIFY(item("workerName3") && item("job0More") && item("skipCover"));
        auto *list=item("queueList");
        QVERIFY(list);
        auto *more=item("job0More");
        QTRY_VERIFY(list->boundingRect().contains(more->mapRectToItem(list,more->boundingRect())));
        capture("compact-queue");
        QVERIFY(click("job0More"));
        QTRY_VERIFY(popup("options"));
    }

    void stableLocalModelTabs() {
        status["config"]=QVariantMap{{"models","~/Models"},{"music","~/Music/Gen Tracks"}};
        const QVariantMap voice{{"id","kokoro"},{"name","Kokoro"},{"ready",false},{"bytes",353746785},
            {"voices",QStringList{"af_heart"}},{"hardware",QStringList{"cpu"}},{"compatible",true}};
        status["podcast"]=QVariantMap{{"engines",QVariantList{voice}}};
        artworkModels();
        for(const QSize size:{QSize(1280,840),QSize(814,938),QSize(600,440)}){
            window->resize(size);
            receive("draft",QVariantMap{{"zoom",size.width()==600?120:100}});
            QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::AltModifier);
            QTRY_VERIFY(popup("settingsDialog"));
            auto *dialog=window->findChild<QObject *>("settingsDialog");
            const auto bounds=[&](const QString &name) {
                auto *part=item(name);
                return part?part->mapRectToScene(part->boundingRect()):QRectF();
            };
            const auto height=dialog->property("height").toReal();
            const auto tabs=bounds("speechModels");
            const auto search=bounds("modelSearch");
            const auto footer=bounds("settingsDialogAccept");
            const QRectF screen(QPointF(),size);
            QVERIFY(screen.contains(tabs)&&screen.contains(search)&&screen.contains(footer));
            for(const auto &name:QStringList{"speechModels","artworkModels","musicModels"}){
                QVERIFY(click(name));
                QTRY_VERIFY(item(name)->property("active").toBool());
                QVERIFY(!popup("speechEngines"));
                QCOMPARE(window->property("dialogDepth").toInt(),1);
                QCOMPARE(dialog->property("height").toReal(),height);
                QCOMPARE(bounds("speechModels"),tabs);
                QCOMPARE(bounds(name=="speechModels"?"speechSearch":"modelSearch"),search);
                QCOMPARE(bounds("settingsDialogAccept"),footer);
                const auto list=bounds("localModelList");
                QVERIFY(list.height()>0&&list.bottom()<footer.top());
                if(name=="speechModels")QVERIFY(item("setupVoice0"));
                capture(QString("models-%1-%2").arg(size.width()).arg(name));
            }
            item("musicModels")->forceActiveFocus(Qt::TabFocusReason);
            QTest::keyClick(window,Qt::Key_Right);
            QTRY_VERIFY(item("speechModels")->property("active").toBool());
            QTest::keyClick(window,Qt::Key_Escape);
            QTRY_VERIFY(!modal());
        }
        QVERIFY(last("local").isEmpty());
        QVERIFY(last("installModel").isEmpty());
    }

    void compactModelDialogs() {
        window->resize(600,440);
        receive("draft",QVariantMap{{"zoom",120}});
        artworkModels();
        QTest::keyClick(window,Qt::Key_G,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("coverDialog"));
        coverInfo();
        auto *chooser=item("coverChooseImage");
        auto *accept=item("coverDialogAccept");
        QVERIFY(chooser && accept);
        QVERIFY(chooser->mapToScene(QPointF(0,chooser->height())).y()<=accept->mapToScene(QPointF()).y());
        capture("compact-artwork");
        chooser->forceActiveFocus(Qt::TabFocusReason);
        QTest::keyClick(window,Qt::Key_Tab);
        auto *next=window->activeFocusItem();
        QVERIFY(next && next!=chooser);
        QTRY_VERIFY(next->mapToScene(QPointF(0,next->height())).y()<=accept->mapToScene(QPointF()).y());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("settingsPane1"));
        auto *dialog=window->findChild<QObject *>("settingsDialog");
        const auto right=dialog->property("x").toReal()+dialog->property("width").toReal()-dialog->property("inset").toReal();
        for(const auto *name:{"settingsPane4","scanModels","artworkModels","modelHardware"}){
            auto *part=item(name);
            QVERIFY2(part && part->mapToScene(QPointF(part->width(),0)).x()<=right+1,name);
        }
        capture("compact-models");
    }

    void compactEqualizerRtl() {
        window->resize(600,440);
        receive("draft",QVariantMap{{"zoom",120}});
        connect(translator.get(),&Translator::changed,engine.get(),&QQmlEngine::retranslate);
        QFile language(temp.filePath("language"));
        QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
        language.write("ar");
        language.close();
        const auto restore=qScopeGuard([&]{language.remove();});
        QTRY_VERIFY(translator->rtl());
        QTest::keyClick(window,Qt::Key_E,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("equalizerDialog"));
        for(const auto *name:{"eqReset","eqBand0","eqBand10","eqPreset"}){
            auto *part=item(name);
            QVERIFY2(part && QRectF(QPointF(),window->size()).contains(part->mapRectToScene(part->boundingRect())),name);
        }
        capture("compact-equalizer-rtl");
    }

    void compactPlayerAndLibraryActions() {
        window->resize(646,458);
        QTest::qWait(60);
        QVERIFY(click("playerMore"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Shuffle"));
        QTRY_VERIFY(item("player")->property("shuffle").toBool());
        QVERIFY(click("navMore"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Favorites"));
        page("favorites");
        window->resize(1380,900);
        QTRY_VERIFY(item("navFavorites") && item("shuffle"));
        QVERIFY(item("shuffle")->property("active").toBool());
    }

    void sidebarKeepsPlaylistAndSettingsReachable() {
        const QList<QSize> sizes{{600,440},{646,458},{640,920},{740,580},{1100,460},
                                 {1100,580},{1100,745},{1120,815},
                                 {1300,860},{1380,900},{1650,1024},{1920,1080}};
        for(const auto &size:sizes){
            receive("updates",QVariantMap{{"managed",true},{"phase","current"}});
            window->resize(size);
            QTest::qWait(55);
            auto *settings=item("navSettings");
            auto *playerBar=item("player");
            auto *first=item("playlist0");
            QVERIFY(settings&&playerBar&&first);
            auto bottom=[](QQuickItem *row){return row->mapToScene(QPointF(0,row->height())).y();};
            const QString dimensions=QString("%1x%2").arg(size.width()).arg(size.height());
            QVERIFY2(bottom(settings)<=playerBar->mapToScene(QPointF()).y(),qPrintable(dimensions));
            QVERIFY2(bottom(first)<=settings->mapToScene(QPointF()).y(),qPrintable(dimensions));
            receive("updates",QVariantMap{{"managed",true},{"phase","ready"},{"latest","v0.15.0-build.11"}});
            QTest::qWait(55);
            auto *update=item("navUpdate");
            first=item("playlist0");
            QVERIFY2(update&&first,qPrintable(dimensions));
            QVERIFY2(bottom(first)<=update->mapToScene(QPointF()).y(),qPrintable(dimensions));
            QVERIFY2(bottom(update)<=settings->mapToScene(QPointF()).y(),qPrintable(dimensions));
            QVERIFY2(bottom(settings)<=playerBar->mapToScene(QPointF()).y(),qPrintable(dimensions));
        }
    }

    void mediaFromPlaylistAndCompactWindow() {
        QVERIFY(click("playlist0"));
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Manage tracks"));
        QTRY_COMPARE(window->property("page").toString(),"media");
        QTRY_VERIFY(item("mediaPlaylist") && item("mediaCount"));
        QTRY_COMPARE(item("mediaPlaylist")->property("value").toInt(),7);
        QCOMPARE(item("mediaCount")->property("text").toString(),"2 tracks");
        QVERIFY(click("mediaOpenPlaylist"));
        page("playlist");
        QCOMPARE(window->property("playlistId").toInt(),7);
        window->resize(740,580);
        QTest::qWait(60);
        control(Qt::Key_8);
        page("media");
        QTRY_VERIFY(item("mediaRow0"));
        QCOMPARE(item("mediaPlaylist")->property("value").toInt(),0);
        QVERIFY(click("mediaSelectAll"));
        capture("mediaCompact");
        QVERIFY(click("mediaEdit"));
        QTRY_VERIFY(popup("mediaEditor"));
        QVERIFY(click("applyalbum"));
        QVERIFY(click("bulkTagMode"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        QVERIFY(click("applytags"));
        QVERIFY(click("mediaEditorAccept"));
        auto edit=last("edit");
        auto empty=edit.value("fields").toMap();
        QCOMPARE(empty.size(),2);
        QVERIFY(empty.contains("album")&&empty.value("album").toString().isEmpty());
        QVERIFY(empty.contains("tags")&&empty.value("tags").toString().isEmpty());
        QCOMPARE(edit.value("transform").toMap().value("append_tags").toBool(),false);
        QCOMPARE(edit.value("ids").toList().size(),6);
        backend->receive({{"event","batchEdited"},{"ids",edit["ids"]},{"fields",empty},{"changed",0}});
        QTRY_VERIFY(!modal());
        QVERIFY(click("navStudio"));
        QCOMPARE(item("trackDestination")->property("value").toInt(),7);
    }

    void mediaFilesAndTrash() {
        auto songs=tracks["tracks"].toList();
        for(int i=0;i<2;i++){
            auto song=songs.at(i).toMap();
            auto meta=song["meta"].toMap();
            meta["trashed"]=true;
            song["meta"]=meta;
            songs[i]=song;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
        QVERIFY(click("navMedia"));
        QTRY_VERIFY(item("mediaRow0"));
        QVERIFY(click("checkFiles"));
        QVERIFY(!last("checkMedia").isEmpty());
        backend->receive({{"event","mediaReport"},{"issues",QVariantMap{{"3","missing"},{"5","changed"}}}});
        QTRY_VERIFY(item("mediaProblems"));
        QVERIFY(click("mediaProblems"));
        QTRY_COMPARE(item("mediaCount")->property("text").toString(),"2 tracks");
        QVERIFY(click("mediaCheck0"));
        capture("mediaMissing");
        QVERIFY(click("mediaRelink"));
        backend->folderSelected("relink","/example/new folder");
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("relinkMedia").isEmpty());
        QVERIFY(click("confirmAccept"));
        QCOMPARE(last("relinkMedia").value("ids").toList(),QVariantList({3}));
        QTRY_VERIFY(!modal());
        QVERIFY(click("clearMediaFilters"));
        QVERIFY(click("mediaScope"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice2"));
        QTRY_COMPARE(item("mediaCount")->property("text").toString(),"2 tracks");
        QVERIFY(click("mediaSelectAll"));
        QVERIFY(!item("mediaEdit"));
        QVERIFY(click("mediaRestore"));
        QCOMPARE(last("edit").value("ids").toList(),QVariantList({1,2}));
        QVERIFY(!last("edit").value("fields").toMap().value("trashed").toBool());
        QVERIFY(click("mediaTrash"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("forget").isEmpty());
        QVERIFY(click("confirmAccept"));
        QCOMPARE(last("forget").value("ids").toList(),QVariantList({1,2}));
    }

    void playlistAndPrompt() {
        QVERIFY(click("newPlaylist"));
        QTRY_VERIFY(popup("nameDialog"));
        type("calm");
        QTest::keyClick(window, Qt::Key_Return);
        QCOMPARE(last("playlist").value("name").toString(), "calm");
        backend->receive({{"event", "playlistSaved"}, {"id", 7}});
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        page("playlist");
        QVERIFY(click("track0More"));
        QTRY_VERIFY(popup("options"));
        capture("playlistMenu");
        QVERIFY(clickOption("Playlist actions"));
        QTRY_VERIFY(item("menuBack"));
        capture("playlistActions");
        QVERIFY(click("choice3"));
        QTRY_COMPARE(last("moveTrack").value("list").toInt(), 7);
        QCOMPARE(last("moveTrack").value("id").toInt(), 2);
        QCOMPARE(last("moveTrack").value("up").toBool(), false);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        control(Qt::Key_P);
        QTRY_VERIFY(popup("addDialog"));
        QVERIFY(click("addTo7"));
        QCOMPARE(last("membership").value("id").toInt(), 2);
        QCOMPARE(last("membership").value("present").toBool(), false);
        QVERIFY(click("addDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        control(Qt::Key_1);
        QVERIFY(click("inspire"));
        QVERIFY(click("savePrompt"));
        QTRY_VERIFY(popup("nameDialog"));
        type("new sound");
        QVERIFY(click("nameDialogAccept"));
        QCOMPARE(last("preset").value("name").toString(), "new sound");
        QVERIFY(!last("preset").value("recipe").toMap().value("prompt").toString().isEmpty());
        backend->receive({{"event", "presetSaved"}});
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        control(Qt::Key_5);
        page("prompts");
        capture("prompts");
    }

    void liveQueue() {
        QVariantList jobs;
        const QStringList states{"running", "queued", "queued", "failed", "complete"};
        for (int i = 0; i < states.size(); ++i) {
            auto r = recipe;
            r["title"] = QString("Night lights · %1").arg(i+1, 2, 10, QChar('0'));
            r["seed"] = 501 + i;
            jobs << QVariantMap{{"id", i+201}, {"recipe", r}, {"state", states[i]}, {"stage", "planning"},
                                {"number", i+1}, {"total", 5}, {"batch", 9}, {"track", i==4?2:0}, {"progress", 0.2},
                                {"error", "No space left on device"}};
        }
        auto currentJob=jobs[0].toMap();
        currentJob["started"]=QDateTime::currentMSecsSinceEpoch()-10000;
        jobs[0]=currentJob;
        QVariantMap speeds{{"flash",QVariantMap{{"speed",0.5},{"samples",5}}}};
        receive("queue", QVariantMap{{"jobs", jobs}, {"paused", false},{"rates",speeds}});
        backend->receive({{"event", "progress"}, {"id", 201}, {"stage", "diffusion"}, {"progress", 0.68}});
        backend->receive({{"event","preview"},{"id",201},{"path",sample},{"duration",24}});
        QTRY_VERIFY(item("previewStrip"));
        QTest::qWait(65);
        capture("earlyPreview");
        QVERIFY(click("previewStrip"));
        QTRY_VERIFY_WITH_TIMEOUT(window->property("monitoring").toBool(), 2200);
        QVERIFY(last("played").isEmpty());
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0"));
        QTRY_VERIFY(!last("resources").isEmpty());
        QVariantMap gpu{{"name","Test GPU"},{"used",4096},{"total",8192},{"free",3767},{"utilization",68},{"temperature",56}};
        QVariantMap sampleStats{{"gpu",gpu},{"free",320LL*1024*1024*1024},{"available",40LL*1024*1024*1024},{"workers",QVariantList{}}};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_COMPARE(item("gpuMemory")->property("text").toString(),"4.0 / 8.0 GiB");
        QTRY_COMPARE(item("modelStatus")->property("text").toString(),"Local models idle");
        QCOMPARE(item("ramAvailable")->property("text").toString(),"40.0 GiB RAM available");
        QVariantMap worker{{"model","flash"},{"pid",48912},{"ram",8LL*1024*1024*1024},{"vram",3584LL*1024*1024}};
        sampleStats["workers"]=QVariantList{worker};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_VERIFY(item("workerName0"));
        QCOMPARE(item("workerName0")->property("text").toString(),"Flash");
        QCOMPARE(item("workerPid0")->property("text").toString(),"PID 48912");
        QCOMPARE(item("workerUsage0")->property("text").toString(),"RAM  8.0 GiB     VRAM  3.5 GiB");
        QTRY_VERIFY(item("job0Elapsed"));
        QVERIFY(item("queueStats")->property("remaining").toInt()>345);
        QVERIFY(item("queueStats")->property("remaining").toInt()<372);
        QVERIFY(click("job0Preview"));
        QTRY_VERIFY(!window->property("monitoring").toBool());
        QCOMPARE(item("job0")->property("fraction").toDouble(), 0.68);
        capture("queue");
        worker["model"]="xl-sft";
        worker["language_model"]="acestep-5Hz-lm-1.7B";
        worker.remove("vram");
        sampleStats["workers"]=QVariantList{worker};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_VERIFY(item("workerName0") && item("workerName0")->property("text").toString().contains("5Hz 1.7B"));
        QVERIFY(item("workerUsage0")->property("text").toString().endsWith("—"));
        worker["model"]="minimax-gguf";
        worker.remove("language_model");
        worker["vram"]=3584LL*1024*1024;
        worker["processes"]=QVariantList{
            QVariantMap{{"name","python3"},{"pid",48912},{"ram",16LL*1024*1024},{"vram",0}},
            QVariantMap{{"name","mm-synth"},{"pid",48956},{"ram",8176LL*1024*1024},{"vram",3584LL*1024*1024}}};
        sampleStats["workers"]=QVariantList{worker};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_VERIFY(click("modelMemoryInfo"));
        QTRY_VERIFY(popup("modelMemory"));
        QTRY_VERIFY(item("processVram48956"));
        QCOMPARE(item("processVram48956")->property("text").toString(),"3.5 GiB");
        QCOMPARE(item("processVram48912")->property("text").toString(),"0 MiB");
        capture("modelMemory");
        worker["model"]="flash";
        worker["language_model"]="lm-int4";
        worker["architecture"]="qwen3_5";
        sampleStats["workers"]=QVariantList{worker};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_VERIFY(item("workerArchitecture0") && item("workerArchitecture0")->property("text").toString()=="Qwen3.5");
        QCOMPARE(item("workerName0")->property("text").toString(),"Flash  +  LM INT4");
        sampleStats["workers"]=QVariantList{};
        backend->receive({{"event","resources"},{"value",sampleStats}});
        QTRY_COMPARE(item("memorySummary")->property("text").toString(),"Local models idle");
        QVERIFY(click("modelMemoryAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(),1700);
        QTRY_VERIFY(!item("workerName0"));
        QTRY_VERIFY(item("modelStatus")->isVisible());
        QVERIFY(click("queuePause"));
        QVERIFY(last("pause").value("paused").toBool());
        QVERIFY(click("job2More"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QCOMPARE(last("next").value("id").toInt(), 203);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QVERIFY(click("job1Stop"));
        QCOMPARE(last("cancel").value("id").toInt(), 202);
        QVERIFY(click("job3Retry"));
        QCOMPARE(last("retry").value("id").toInt(), 204);
        QVERIFY(click("job0Stop"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QCOMPARE(last("cancel").value("id").toInt(), 201);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
    }

    void noLostEditsAndSmallWindows() {
        window->resize(750, 590);
        QTest::qWait(60);
        QVERIFY(click("titleInput"));
        type("keep this");
        QVERIFY(last("played").isEmpty());
        QVERIFY(click("modelSettings"));
        QTRY_VERIFY(popup("tuningDialog"));
        QVERIFY(click("stepsPlus"));
        QVERIFY(click("tuningDialogAccept"));
        QCOMPARE(last("tuning").value("settings").toMap().value("steps").toInt(),17);
        backend->receive({{"event", "tuningSaved"}, {"model", "flash"}});
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1700);
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(popup("editor"));
        type("unpublished");
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(popup("confirm"), 1800);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!popup("confirm"), 1800);
        QVERIFY(popup("editor"));
        QCOMPARE(item("editTitle")->property("text").toString(), "unpublished");
        QTRY_COMPARE(last("draft").value("value").toMap().value("recipe").toMap().value("title").toString(), "keep this");
    }

    void multiSelectionAndDrag() {
        control(Qt::Key_2);
        QTRY_VERIFY(item("selectTracks"));
        QVERIFY(click("selectTracks"));
        QVERIFY(click("track0Select"));
        QVERIFY(click("track2Select"));
        capture("select");
        QVERIFY(click("selectionPlaylist"));
        QTRY_VERIFY(popup("addDialog"));
        QVERIFY(click("addTo7"));
        QCOMPARE(last("membership").value("ids").toList(), QVariantList({1,3}));
        QCOMPARE(last("membership").value("present").toBool(), true);
        QVERIFY(click("addDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1800);
        control(Qt::Key_A);
        QTRY_VERIFY(item("selectionOptions"));
        QVERIFY(click("selectionOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice1"));
        const auto selected=last("edit").value("ids").toList();
        QCOMPARE(selected.size(), 6);
        QCOMPARE(last("edit").value("fields").toMap().value("favorite").toBool(), true);
        backend->receive({{"event","batchEdited"},{"ids",selected},{"fields",QVariantMap{{"favorite",true}}}});
        QTRY_VERIFY_WITH_TIMEOUT(!modal(), 1800);
        control(Qt::Key_G);
        QTRY_VERIFY(item("tile0"));
        QVERIFY(click("selectTracks"));
        QVERIFY(click("tile0Select"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(item("selectTracks"), 1400);
        control(Qt::Key_G);
        QVERIFY(click("playlist0"));
        QTRY_VERIFY(item("track0Drag") && item("track1Drag"));
        const auto from = item("track0Drag")->mapToScene(QPointF(8,19)).toPoint();
        const auto to = item("track1Drag")->mapToScene(QPointF(8,19)).toPoint();
        QTest::mousePress(window, Qt::LeftButton, Qt::NoModifier, from);
        QTest::mouseMove(window, (from+to)/2, 35);
        QTest::mouseMove(window, to, 35);
        capture("reorder");
        QTest::mouseRelease(window, Qt::LeftButton, Qt::NoModifier, to);
        QCOMPARE(last("moveTrack").value("id").toInt(),2);
        QCOMPARE(last("moveTrack").value("target").toInt(),1);
        QCOMPARE(last("moveTrack").value("list").toInt(),7);
    }

    void mediaKeysUseOnlyTheLibraryPlayer() {
        // Registered in CMake inside a fresh dbus-run-session.
        const auto bus=QDBusConnection::sessionBus();
        QVERIFY(bus.isConnected());
        const auto name=QStringLiteral("org.mpris.MediaPlayer2.gen_tracks");
        QVERIFY(!bus.interface()->isServiceRegistered(name).value());
        backend->start();
        QVERIFY(click("track0Play"));
        QTRY_VERIFY_WITH_TIMEOUT(playing(),3000);
        QTRY_VERIFY_WITH_TIMEOUT(bus.interface()->isServiceRegistered(name).value(),2000);
        QDBusInterface control(name,"/org/mpris/MediaPlayer2","org.mpris.MediaPlayer2.Player",bus);
        QVERIFY(control.isValid());
        QCOMPARE(control.property("PlaybackStatus").toString(), "Playing");
        const auto tags=backend->media()->properties.value("Metadata").toMap();
        QCOMPARE(tags.value("xesam:title").toString(),"Night lights");
        QVERIFY(!tags.contains("xesam:url"));
        QCOMPARE(tags.value("mpris:length").toLongLong(),62000000LL);
        QVERIFY(control.call("Pause").type()!=QDBusMessage::ErrorMessage);
        QTRY_VERIFY(!playing());
        QVERIFY(control.call("Seek",QVariant::fromValue(5000000LL)).type()!=QDBusMessage::ErrorMessage);
        QTRY_VERIFY_WITH_TIMEOUT(control.property("Position").toLongLong()>=5000000LL,2000);
        QVERIFY(control.setProperty("Shuffle",true));
        QTRY_VERIFY(item("player")->property("shuffle").toBool());
        QVERIFY(control.setProperty("Shuffle",false));
        QVERIFY(control.setProperty("LoopStatus","Playlist"));
        QTRY_COMPARE(item("player")->property("repeatMode").toInt(),1);
        QVERIFY(control.call("Next").type()!=QDBusMessage::ErrorMessage);
        QTRY_COMPARE(item("nowTitle")->property("text").toString(),"High tide");
        QTRY_VERIFY(playing());
        QVERIFY(control.call("Stop").type()!=QDBusMessage::ErrorMessage);
        QTRY_COMPARE(control.property("PlaybackStatus").toString(),"Stopped");
    }

    void trackRowsSurvivePageSwitches() {
        window->resize(1380,900);
        receive("draft",QVariantMap{{"zoom",100},{"motion",false}});
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),100);
        QPointer<QQuickItem> studioRow=item("track0");
        QVERIFY(studioRow);
        const auto height=studioRow->height();
        control(Qt::Key_8);
        page("media");
        QTRY_VERIFY(item("mediaRow0"));
        QPointer<QQuickItem> mediaRow=item("mediaRow0");
        control(Qt::Key_Equal);
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),110);
        QVERIFY(studioRow && studioRow->height()==height);
        control(Qt::Key_1);
        page("studio");
        QTRY_VERIFY(studioRow && studioRow==item("track0"));
        QTRY_VERIFY(studioRow->height()>height);
        control(Qt::Key_8);
        page("media");
        QTRY_VERIFY(mediaRow && mediaRow==item("mediaRow0"));

        // A real membership change must still reach the inactive list.
        auto library=tracks;
        auto songs=library.value("tracks").toList();
        songs.removeFirst();
        library["tracks"]=songs;
        receive("library",library);
        QTRY_COMPARE(item("mediaTable")->property("count").toInt(),5);
        control(Qt::Key_1);
        page("studio");
        QTRY_COMPARE(item("trackList")->property("count").toInt(),5);
        QTRY_VERIFY(item("track0Heart") && item("track0Heart")->property("solid").toBool());
    }

    void listStaysPutOnMetadataChanges() {
        auto library=tracks;
        auto songs=tracks.value("tracks").toList();
        const QVariantMap base=songs.first().toMap();
        for (int i=7;i<=230;++i) {
            auto song=base;
            song.insert("id",i);
            songs << song;
        }
        library.insert("tracks",songs);
        receive("library",library);
        auto *list=item("trackList");
        QVERIFY(list);
        QTRY_COMPARE(list->property("count").toInt(),230);
        list->setProperty("contentY",1780);
        QTest::qWait(70);
        const auto before=list->property("contentY").toDouble();
        QVERIFY(before>=1700);
        auto song=songs.at(24).toMap();
        auto meta=song.value("meta").toMap();
        meta["favorite"]=true;
        song["meta"]=meta;
        songs[24]=song;
        library["tracks"]=songs;
        receive("library",library);
        QTest::qWait(70);
        QCOMPARE(list->property("contentY").toDouble(),before);
        QTRY_VERIFY(item("track24Heart") && item("track24Heart")->property("solid").toBool());
        backend->receive({{"event","playCount"},{"id",25},{"plays",1},{"played",777}});
        QTest::qWait(50);
        QCOMPARE(list->property("contentY").toDouble(),before);
    }
    void dropFilesIntoTheStudio() {
        auto drop = [&](const QList<QUrl> &urls, int height, int x=-1) {
            QMimeData mime;
            mime.setUrls(urls);
            if(x<0)x=window->width()/2;
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
            const QPointF at(x, height);
#else
            const QPoint at(x, height);
#endif
            QDragEnterEvent enter(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &enter);
            if (!enter.isAccepted()) return false;
            QDropEvent event(at, Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &event);
            return event.isAccepted();
        };
        const QUrl track = QUrl::fromLocalFile(sample);
        QVERIFY(drop({track}, 163));
        QTRY_VERIFY(popup("referenceDialog"));
        auto *dialog = window->findChild<QObject *>("referenceDialog");
        QCOMPARE(last("analyze").value("path").toString(), sample);
        QVERIFY(last("import").isEmpty());
        const auto song = tracks.value("tracks").toList().first();
        // An earlier file may still be finishing its analysis after a new drop.
        backend->receive({{"event","reference"},{"track",song},{"path","older.flac"}});
        QVERIFY(dialog->property("analyzing").toBool());
        backend->receive({{"event","reference"},{"track",song},{"path",sample}});
        QVERIFY(!dialog->property("analyzing").toBool());
        QVERIFY(click("referenceDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(item("studio")->property("reference").toMap().value("path").toString(), sample);

        QVERIFY(drop({track}, window->height()-185));
        QCOMPARE(last("import").value("paths").toList().size(), 1);
        QVERIFY(drop({track, track}, 163));
        QCOMPARE(last("import").value("paths").toList().size(), 2);
        QVERIFY(!modal());
        backend->receive({{"event","mediaStarted"}});
        backend->receive({{"event","index"},{"done",3},{"total",77}});
        QVERIFY(item("importProgress"));
        backend->receive({{"event","mediaFinished"}});
        QVERIFY(!item("importProgress"));
        artworkModels(false);
        const auto prior=last("import");
        const auto image=QUrl::fromLocalFile(temp.filePath("local cover.WEBP"));
        QTRY_VERIFY(item("track1"));
        auto *row=item("track1");
        const auto y=row->mapToScene(QPointF(0,row->height()/2)).y();
        QVERIFY(drop({image}, int(y)));
        QTRY_VERIFY(popup("coverDialog"));
        QCOMPARE(last("coverInfo")["title"].toString(),"High tide");
        QCOMPARE(last("import"),prior);
        QCOMPARE(last("artwork")["path"].toString(),image.toLocalFile());
        backend->receive({{"event","artwork"},{"id","1234567812345678"},{"path",image.toLocalFile()},
                          {"token",last("artwork")["token"]}});
        QTRY_COMPARE(item("coverPreview")->property("custom").toString(),"1234567812345678");
        QVERIFY(!item("coverReuse"));
        QVERIFY(last("edit").isEmpty());
        QVERIFY(click("coverDialogAccept"));
        QCOMPARE(last("edit")["id"].toInt(),2);
        QCOMPARE(last("edit")["fields"].toMap()["artwork"].toString(),"1234567812345678");
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(last("local").isEmpty());
        QTRY_VERIFY(!modal());
        const auto dropOn = [&](const QString &name) {
            QTRY_VERIFY(item(name));
            auto *target=item(name);
            const auto at=target->mapToScene(QPointF(target->width()/2,target->height()/2)).toPoint();
            QVERIFY(drop({image},at.y(),at.x()));
            QTRY_VERIFY(popup("coverDialog"));
            backend->receive({{"event","artwork"},{"id","1234567812345678"},{"path",image.toLocalFile()},
                              {"token",last("artwork")["token"]}});
            QTRY_VERIFY(item("coverDialogAccept")->isEnabled());
            QVERIFY(click("coverDialogAccept"));
            QTRY_VERIFY(!modal());
        };
        control(Qt::Key_2);
        page("all");
        control(Qt::Key_G);
        dropOn("tile2");
        QCOMPARE(last("edit")["id"].toInt(),3);
        control(Qt::Key_8);
        page("media");
        dropOn("mediaRow3");
        QCOMPARE(last("edit")["id"].toInt(),4);
        QVERIFY(click("mediaCheck0"));
        QVERIFY(click("mediaCheck1"));
        dropOn("mediaRow3");
        QCOMPARE(last("edit")["ids"].toList(),QVariantList({1,2}));
        QCOMPARE(last("import"),prior);
    }
    void coverChooserKeepsParentDraft() {
        artworkModels(false);
        QTest::keyClick(window,Qt::Key_F2);
        QTRY_VERIFY(popup("editor"));
        QVERIFY(click("editGenerateCover"));
        QTRY_VERIFY(popup("coverDialog"));
        QVERIFY(click("coverChooseImage"));
        const auto path=temp.filePath("my photo.jpg");
        emit picker.openSelected({QUrl::fromLocalFile(path)});
        const auto token=last("artwork")["token"].toInt();
        QVERIFY(token>0);
        backend->receive({{"event","artwork"},{"id","1111111111111111"},{"path",path},{"token",token-1}});
        QVERIFY(!item("coverDialogAccept")->isEnabled());
        backend->receive({{"event","artwork"},{"id","2222222222222222"},{"path",path},{"token",token}});
        QTRY_VERIFY(item("coverDialogAccept")->isEnabled());
        QCOMPARE(item("coverPreview")->property("custom").toString(),"2222222222222222");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(!item("customArt"));
        QVERIFY(last("edit").isEmpty());
        QVERIFY(last("local").isEmpty());
    }
    void bulkImage() {
        control(Qt::Key_2);
        page("all");
        control(Qt::Key_A);
        QTest::keyClick(window,Qt::Key_F2);
        QTRY_VERIFY(popup("mediaEditor"));
        QVERIFY(click("bulkImage"));
        const auto path=temp.filePath("my cover.png");
        emit picker.openSelected({QUrl::fromLocalFile(path)});
        backend->receive({{"event","artwork"},{"id","0123456789abcdef"},{"path",path},
                          {"token",last("artwork")["token"]}});
        QTRY_VERIFY(item("mediaEditorAccept")->isEnabled());
        QVERIFY(click("mediaEditorAccept"));
        QCOMPARE(last("edit")["ids"].toList().size(),6);
        QCOMPARE(last("edit")["fields"].toMap()["artwork"].toString(),"0123456789abcdef");
    }
    void customArtwork() {
        QTest::keyClick(window, Qt::Key_F2);
        QTRY_VERIFY(popup("editor"));
        QVERIFY(click("pickArtwork"));
        const auto path = temp.filePath("my picture.png");
        emit picker.openSelected({QUrl::fromLocalFile(path)});
        QCOMPARE(last("artwork").value("path").toString(), path);
        const QString artworkId = "0123456789abcdef";
        const QString root = temp.filePath("Music Library/作品");
        status["storage"] = root;
        receive("status", status);
        QVERIFY(QDir().mkpath(root + "/artwork"));
        QImage test(150,150,QImage::Format_RGB32);
        test.fill(QColor(0,253,204));
        QVERIFY(test.save(root + "/artwork/" + artworkId + ".jpg"));
        backend->receive({{"event","artwork"},{"id",artworkId},{"path",path},{"token",last("artwork")["token"]}});
        QTRY_VERIFY(item("customArt"));
        auto *image = item("customArt");
        const auto painted = [&] {
            const QPoint pos = image->mapToScene(image->boundingRect().center()).toPoint();
            const auto pixel = window->grabWindow().pixelColor(pos);
            return pixel.red()<5 && pixel.green()>248 && pixel.blue()>200;
        };
        QTRY_VERIFY(painted());
        QVERIFY(click("editorAccept"));
        QCOMPARE(last("edit").value("fields").toMap().value("artwork").toString(), artworkId);
    }
    void rateAndReviewTakes() {
        QVERIFY(click("titleInput"));
        type("saw5");
        QVERIFY(last("edit").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        control(Qt::Key_6);
        page("review");
        QVERIFY(click("track0Review"));
        QTRY_VERIFY(popup("reviewDialog"));
        QVERIFY(click("reviewStar4"));
        QVERIFY(click("markshortlist"));
        capture("review");
        QVERIFY(click("reviewDialogAccept"));
        QTRY_VERIFY(!modal());
        const auto fields=last("edit").value("fields").toMap();
        QCOMPARE(fields.value("rating").toInt(),4);
        QCOMPARE(fields.value("review").toString(),"shortlist");
        auto songs=tracks.value("tracks").toList();
        auto track=songs.front().toMap();
        auto meta=track["meta"].toMap();
        meta["rating"]=4;
        meta["review"]="shortlist";
        track["meta"]=meta;
        songs[0]=track;
        tracks["tracks"]=songs;
        receive("library",tracks);
        QTRY_COMPARE(item("trackList")->property("count").toInt(),5);
        QVERIFY(click("reviewTabshortlist"));
        QTRY_COMPARE(item("trackList")->property("count").toInt(),1);
        QTest::keyClick(window,Qt::Key_5);
        QTRY_COMPARE(last("edit").value("fields").toMap().value("rating").toInt(),5);
        QTest::keyClick(window,Qt::Key_W);
        QTRY_COMPARE(last("edit").value("fields").toMap().value("review").toString(),"winner");
        control(Qt::Key_2);
        control(Qt::Key_A);
        QTest::keyClick(window,Qt::Key_A);
        QTRY_COMPARE(last("edit").value("ids").toList().size(),6);
        QCOMPARE(last("edit").value("fields").toMap().value("review").toString(),"archive");
    }
    void createAlbumsAndSmartPlaylists() {
        control(Qt::Key_2);
        page("all");
        control(Qt::Key_A);
        QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("albumDialog"));
        type("summer");
        QVERIFY(click("albumArtist"));
        type("team");
        capture("createAlbum");
        QVERIFY(click("albumDialogAccept"));
        auto edit = last("edit");
        auto fields = edit.value("fields").toMap();
        QCOMPARE(edit.value("ids").toList().size(),6);
        QCOMPARE(fields.value("album").toString(),"summer");
        QCOMPARE(fields.value("artist").toString(),"team");
        QVERIFY(!fields.contains("artwork"));
        auto songs = tracks.value("tracks").toList();
        for (auto &song : songs) {
            auto t = song.toMap();
            auto meta = t.value("meta").toMap();
            meta.insert(fields);
            t["meta"]=meta;
            song=t;
        }
        tracks["tracks"]=songs;
        backend->receive({{"event","batchEdited"},{"fields",fields},{"ids",edit.value("ids")}});
        receive("library",tracks);
        QTRY_VERIFY(!modal());
        page("album");
        QTRY_VERIFY(item("track5"));
        control(Qt::Key_7);
        page("albums");
        QTRY_VERIFY(item("album0"));
        QTRY_VERIFY(item("album0")->mapToScene(QPointF()).y() > 50);
        QTest::qWait(40);
        capture("albums");
        QVERIFY(click("album0"));
        page("album");
        QVERIFY(click("albumEdit"));
        QTRY_VERIFY(popup("albumDialog"));
        QCOMPARE(item("albumName")->property("text").toString(),"summer");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTest::keyClick(window, Qt::Key_M, Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("smartDialog"));
        type("keepers");
        QVERIFY(click("smartStar4"));
        QVERIFY(click("smartFavorite"));
        QVERIFY(click("smartLow"));
        type("91");
        QVERIFY(click("smartHigh"));
        type("90");
        QVERIFY(!item("smartDialogAccept")->isEnabled());
        QTest::keyClick(window,Qt::Key_Backspace);
        type("9");
        capture("smart");
        QVERIFY(click("smartDialogAccept"));
        auto smart=last("smart");
        QCOMPARE(smart.value("name").toString(),"keepers");
        auto rule=smart.value("rule").toMap();
        QCOMPARE(rule.value("min_rating").toInt(),4);
        QCOMPARE(rule.value("album").toString(),"summer");
        QVERIFY(rule.value("favorite").toBool());
        QCOMPARE(rule.value("bpm_max").toInt(),99);
        tracks["playlists"]=QVariantList{QVariantMap{{"id",9},{"name","keepers"},{"members",QVariantList{}},{"rule",rule}}};
        receive("library",tracks);
        backend->receive({{"event","smartSaved"},{"id",9}});
        QTRY_VERIFY(!modal());
        page("playlist");
        QVERIFY(!item("track0"));
    }
    void compareAudioAndReference() {
        auto songs=tracks.value("tracks").toList();
        auto song=songs.first().toMap();
        auto r=recipe;
        r["reference"]=QVariantMap{{"path",sample},{"offset",20},{"title","Quiet source"}};
        song["recipe"]=r;
        songs[0]=song;
        tracks["tracks"]=songs;
        receive("library",tracks);
        control(Qt::Key_6);
        page("review");
        control(Qt::Key_B);
        QTRY_VERIFY(popup("compareDialog"));
        auto *compare=window->findChild<QObject *>("compareDialog");
        auto request=last("compare");
        QCOMPARE(request.value("first").toInt(),1);
        QCOMPARE(request.value("second").toInt(),2);
        backend->receive({{"event","audition"},{"duration",62},{"offset",0},{"token",request["token"]},{"levels",QVariantList{-18.,-12.}}});
        QTRY_VERIFY(item("matchVolume")->isEnabled());
        QVERIFY(click("compareWaveA",0.25));
        QTRY_VERIFY(compare->property("playing").toBool());
        QTRY_VERIFY(compare->property("cursor").toDouble()>15.);
        QTest::keyClick(window,Qt::Key_B);
        QTRY_COMPARE(compare->property("side").toInt(),1);
        QTRY_VERIFY(compare->property("playing").toBool());
        QTest::qWait(140);
        QVERIFY(compare->property("cursor").toDouble()>15.);
        QVERIFY(compare->property("cursor").toDouble()<19.);
        capture("audition");
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!compare->property("playing").toBool());
        QVERIFY(click("winnerB"));
        QCOMPARE(last("edit").value("id").toInt(),2);
        QCOMPARE(last("edit").value("fields").toMap().value("review").toString(),"winner");
        QVERIFY(click("compareTrackB"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice0"));
        QTRY_VERIFY(last("compare").value("second").isNull());
        QTRY_VERIFY(!window->findChild<QObject *>("options")->property("visible").toBool());
        backend->receive({{"event","audition"},{"duration",62},{"token",request["token"]},{"levels",QVariantList{-1.,-2.}}});
        QVERIFY(compare->property("busy").toBool());
        backend->receive({{"event","audition"},{"duration",30},{"offset",20},{"reference",songs[1]},
                          {"token",last("compare")["token"]},{"levels",QVariantList{-8.,-9.}}});
        QTRY_VERIFY(compare->property("ready").toBool());
        QTest::qWait(45);
        QVERIFY(click("compareWaveB",0.40));
        QTRY_COMPARE(compare->property("side").toInt(),1);
        QTRY_VERIFY(compare->property("playing").toBool());
        auto *soundB=compare->property("now").value<QObject *>();
        QTRY_VERIFY(soundB->property("position").toDouble()>=31.8);
        QTRY_VERIFY(compare->property("cursor").toDouble()>11.8);
        QVERIFY(compare->property("cursor").toDouble()<15.);
        QVERIFY(!item("winnerB"));
        capture("auditionRef");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(!playing());
        QVERIFY(last("played").isEmpty());
    }
    void variationsAndMultiModelBatch() {
        QTest::keyClick(window, Qt::Key_V);
        QTRY_COMPARE(item("studio")->property("sourceId").toInt(),1);
        QCOMPARE(item("studio")->property("seed").toString(),"");
        QCOMPARE(item("studio")->property("prompt").toString(),"Bright arpeggios");
        QCOMPARE(item("studio")->property("modelId").toString(),"flash");
        QTRY_VERIFY(item("unlinkSource"));
        capture("variation");
        QTest::keyClick(window, Qt::Key_G, Qt::ShiftModifier|Qt::ControlModifier);
        QTRY_VERIFY(popup("modelBatchDialog"));
        QVERIFY(click("modelCountPlus"));
        QVERIFY(click("addModelxl-sft"));
        capture("compareModels");
        QVERIFY(click("modelBatchDialogAccept"));
        auto msg=last("generate");
        QCOMPARE(msg.value("compare").toList(),QVariantList({"turbo","xl-sft"}));
        QCOMPARE(msg.value("count").toInt(),2);
        QCOMPARE(msg.value("recipe").toMap().value("parent").toInt(),1);
        QVERIFY(msg.value("recipe").toMap().value("seed").isNull());
        backend->receive({{"event","enqueued"},{"ids",QVariantList{51,52,53,54,55,56}}});
        QTRY_VERIFY(!modal());
        QVERIFY(click("unlinkSource"));
        QCOMPARE(item("studio")->property("sourceId").toInt(),0);

        auto songs=tracks.value("tracks").toList();
        for(int i=0;i<3;++i){
            auto t=songs[i].toMap();
            auto r=t.value("recipe").toMap();
            if(i!=0)r["parent"]=1;
            r["model"]=QStringList{"flash","turbo","xl-sft"}.at(i);
            t["recipe"]=r;
            t["batch"]=30+i%2;
            t["total"]=2;
            t["take"]=i==2?2:1;
            songs[i]=t;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
        control(Qt::Key_2);
        control(Qt::Key_H);
        QTRY_VERIFY(popup("versionsDialog"));
        QTRY_VERIFY(item("openVersion0"));
        capture("versions");
        QVERIFY(click("openVersion0"));
        QTRY_COMPARE(window->findChild<QObject *>("versionsDialog")->property("focusId").toInt(),2);
        QVERIFY(click("compareVersion0"));
        QTRY_VERIFY(popup("compareDialog"));
        QCOMPARE(last("compare").value("first").toInt(),2);
        QCOMPARE(last("compare").value("second").toInt(),1);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!popup("compareDialog"),1200);
        QTRY_VERIFY_WITH_TIMEOUT(!modal(),1200);
    }
    void searchCommandsWithoutEditingThePrompt() {
        control(Qt::Key_N);
        type("electric dreams");
        QTest::keyClick(window,Qt::Key_P,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("commandPalette"));
        type("smart");
        QTRY_COMPARE(item("commands")->property("count").toInt(),1);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(popup("smartDialog"));
        QVERIFY(item("smartName")->property("text").toString().isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(item("studio")->property("prompt").toString(),"electric dreams");
        QVERIFY(click("quickActions"));
        QTRY_VERIFY(popup("commandPalette"));
        type("morning");
        QTest::keyClick(window,Qt::Key_Return);
        page("playlist");
        QTRY_COMPARE(window->property("playlistId").toInt(),7);
        QVERIFY(click("quickActions"));
        QTRY_VERIFY(popup("commandPalette"));
        type("night");
        QTRY_VERIFY(item("commands")->property("count").toInt()>=2);
        capture("commands");
        QTest::keyClick(window,Qt::Key_Down);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(playing());
        QCOMPARE(last("played").value("id").toInt(),6);
    }
    void exportTheSelectionAndCheckThePattern() {
        control(Qt::Key_2);
        control(Qt::Key_A);
        QTest::keyClick(window, Qt::Key_E, Qt::ShiftModifier|Qt::ControlModifier);
        QTRY_VERIFY(popup("exportSet"));
        QVERIFY(click("exportFolder"));
        control(Qt::Key_A);
        type("copies");
        QVERIFY(click("exportPattern"));
        control(Qt::Key_A);
        type("bad/path");
        QVERIFY(!item("exportSetAccept")->isEnabled());
        control(Qt::Key_A);
        type("mix");
        capture("batchExport");
        QVERIFY(click("exportSetAccept"));
        emit picker.folderSelected(QUrl::fromLocalFile(temp.path()));
        QTRY_COMPARE(last("exportMany").value("ids").toList().size(),6);
        QCOMPARE(last("exportMany").value("path").toString(),temp.filePath("copies"));
        QCOMPARE(last("exportMany").value("pattern").toString(),"mix");
        QCOMPARE(last("exportMany").value("format").toString(),"flac");
        backend->receive({{"event","copies"},{"count",6},{"path",temp.filePath("copies")}});
        QTRY_VERIFY(!modal());
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("appearanceSettings"));
        QVERIFY(click("settingsPane1"));
        QTRY_VERIFY(item("tuneturbo"));
        capture("modelSettings");
        QVERIFY(click("settingsPane2"));
        QTRY_VERIFY(item("automaticBackups"));
        capture("backupSettings");
        QVERIFY(click("automaticBackups"));
        QVERIFY(click("settingsDialogAccept"));
        auto config=last("settings").value("config").toMap();
        QVERIFY(config.contains("automatic_backups")&&!config["automatic_backups"].toBool());
    }
    void localAnalysisAndComparison() {
        QTest::keyClick(window,Qt::Key_I,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("analysisDialog"));
        QVERIFY(last("measure").value("id").toInt()==1);
        QVariantMap result{{"id",1},{"lufs",-15.8},{"bpm",98},{"key","A minor"},{"skipped",0},{"matches",QVariantList{}}};
        backend->receive({{"event","measurement"},{"token",last("measure")["token"]},{"value",result}});
        QVERIFY(!item("analysisDialogAccept")->isEnabled());
        QVERIFY(click("replaceAnalysis"));
        QVERIFY(click("analysisDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(last("edit").value("fields").toMap().value("bpm").toInt(),98);
        QCOMPARE(last("edit").value("fields").toMap().value("key").toString(),"A minor");
        QTest::keyClick(window,Qt::Key_I,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("analysisDialog"));
        backend->receive({{"event","measurement"},{"token",last("measure")["token"]},{"value",result}});
        QVERIFY(click("analyzeOthers"));
        QVERIFY(last("measure").value("similar").toBool());
        const int token=last("measure").value("token").toInt();
        QVERIFY(click("analyzeOthers"));
        QCOMPARE(last("stopMeasurement").value("token").toInt(),token);
        QVERIFY(click("analyzeOthers"));
        result["matches"]=QVariantList{QVariantMap{{"id",2},{"kind","same"}},QVariantMap{{"id",3},{"kind","near"}},
                                       QVariantMap{{"id",4},{"kind","similar"}}};
        backend->receive({{"event","measurement"},{"token",token},{"value",result}});
        QVERIFY(!item("checkMatch0"));
        backend->receive({{"event","measurement"},{"token",last("measure")["token"]},{"value",result}});
        QTRY_VERIFY(item("checkMatch0"));
        QTest::qWait(50);
        capture("analysis");
        QVERIFY(click("checkMatch0"));
        QTRY_VERIFY(popup("compareDialog"));
        QCOMPARE(last("compare").value("second").toInt(),2);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
    }
    void previewAndSaveAnEdit() {
        control(Qt::Key_T);
        QTRY_VERIFY(popup("audioEdit"));
        auto *dialog=window->findChild<QObject *>("audioEdit");
        QVERIFY(click("modeloop"));
        QVERIFY(click("repetitionsPlus"));
        QVERIFY(click("editWave",0.25));
        QVERIFY(click("fadeInPlus"));
        QVERIFY(click("master"));
        QVERIFY(click("eqwarm"));
        QTest::qWait(50);
        capture("mastering");
        QVERIFY(click("targetLoudnessPlus"));
        QVERIFY(click("tryEdit"));
        auto msg=last("editAudio");
        auto plan=msg.value("plan").toMap();
        QCOMPARE(msg.value("id").toInt(),1);
        QVERIFY(!msg.value("save").toBool());
        QCOMPARE(plan.value("mode").toString(),"loop");
        QCOMPARE(plan.value("start").toDouble(),15.5);
        QCOMPARE(plan.value("fade_in").toDouble(),0.1);
        QCOMPARE(plan.value("repeats").toInt(),3);
        QCOMPARE(plan.value("bass").toInt(),3);
        QCOMPARE(plan.value("target").toInt(),-15);
        auto songs=tracks.value("tracks").toList();
        backend->receive({{"event","audioPreview"},{"token",msg["token"]},{"tracks",QVariantList{songs[1]}}});
        QTRY_VERIFY(dialog->property("playing").toBool());
        QVERIFY(click("master"));
        QTRY_COMPARE(last("closeEdit").value("token").toInt(),msg["token"].toInt());
        QVERIFY(!dialog->property("playing").toBool());
        QVERIFY(click("modesplit"));
        QTest::qWait(35);
        QVERIFY(click("tryEdit"));
        msg=last("editAudio");
        QCOMPARE(msg.value("plan").toMap().value("cut").toDouble(),31.);
        backend->receive({{"event","audioPreview"},{"token",msg["token"]},{"tracks",QVariantList{songs[1],songs[2]}}});
        QTRY_VERIFY(item("trySecond"));
        QTest::qWait(50);
        QVERIFY(click("trySecond"));
        QTRY_COMPARE(dialog->property("part").toInt(),1);
        QVERIFY(click("audioEditAccept"));
        QTRY_COMPARE(last("saveEdit").value("token").toInt(),msg["token"].toInt());
        backend->receive({{"event","audioSaved"},{"token",msg["token"]},{"value",QVariantMap{{"ids",QVariantList{1,2}}}}});
        QTRY_VERIFY(!modal());
        QVERIFY(last("played").isEmpty());
    }
    void generateASectionWithoutOverwritingDraft() {
        auto *studio=item("studio");
        const auto original=studio->property("prompt").toString();
        QTest::keyClick(window, Qt::Key_T, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(popup("changeDialog"));
        auto *dialog=window->findChild<QObject *>("changeDialog");
        QCOMPARE(dialog->property("modelId").toString(),"turbo");
        QVERIFY(click("listenRegion"));
        QTRY_VERIFY(dialog->property("playing").toBool());
        QVERIFY(click("changeCountPlus"));
        QVERIFY(click("replaceMode"));
        QTRY_VERIFY(!dialog->property("playing").toBool());
        QVERIFY(click("changeWave",.25));
        QVERIFY(click("changeSettings"));
        QTRY_VERIFY(popup("tuningDialog"));
        QVERIFY(!item("thinking"));
        QVERIFY(click("stepsPlus"));
        QVERIFY(click("tuningDialogAccept"));
        QTRY_VERIFY(!item("tuningDialogAccept"));
        capture("rework");
        QVERIFY(click("changeDialogAccept"));
        const auto msg=last("generate");
        QCOMPARE(msg.value("count").toInt(),2);
        auto r=msg["recipe"].toMap();
        QCOMPARE(r.value("model").toString(),"turbo");
        QCOMPARE(r.value("prompt").toString(),"Bright arpeggios");
        QCOMPARE(r.value("change").toMap().value("mode").toString(),"replace");
        // A quarter of the wave can fall between two physical pixels.
        QVERIFY(qAbs(r.value("change").toMap().value("start").toDouble()-15.5)<0.11);
        QCOMPARE(r.value("settings").toMap().value("steps").toInt(),9);
        QVERIFY(!r.value("settings").toMap().value("thinking").toBool());
        QCOMPARE(r.value("parent").toInt(),1);
        backend->receive({{"event","enqueued"},{"ids",QVariantList{20,21}}});
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("prompt").toString(),original);
        QVERIFY(last("tuning").isEmpty());
        QVERIFY(last("played").isEmpty());
    }
    void setupStemsWithoutChangingMusicModel() {
        const auto music=item("studio")->property("modelId");
        QVariantMap model{{"ready",false},{"runtimeReady",false},{"managed",true},
                          {"downloadBytes",334697255},{"device",QVariantMap{{"backend","CPU"}}}};
        auto scan=[&](){status["stems"]=model;receive("status",status);};
        scan();
        QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("stemsDialog"));
        auto *dialog=window->findChild<QObject *>("stemsDialog");
        QTRY_VERIFY(!dialog->property("canAccept").toBool());
        QVERIFY(dialog->property("blocked").toString().contains("TorchAudio"));
        model["runtimeBytes"]=2000000000;
        model["spaceNeeded"]=2000000000;
        model["weightsReady"]=true;
        model["managed"]=false;
        model["downloadBytes"]=0;
        scan();
        QTRY_VERIFY(dialog->property("canAccept").toBool());
        QCOMPARE(dialog->property("confirmText").toString(),"Set up");
        model["spaceFree"]=1000;
        scan();
        QTRY_VERIFY(!dialog->property("canAccept").toBool());
        model["spaceFree"]=8000000000LL;
        model["weightsReady"]=false;
        model["managed"]=true;
        model["downloadBytes"]=334697255;
        model["runtimeBytes"]=0;
        model["runtimeReady"]=true;
        scan();
        QTRY_COMPARE(dialog->property("confirmText").toString(),"Download 335 MB");
        QVERIFY(click("stemMode2"));
        capture("stemsDownload");
        QVERIFY(last("installModel").isEmpty());
        QVERIFY(click("stemsDialogAccept"));
        QCOMPARE(last("installModel").value("model").toString(),"htdemucs");
        QVERIFY(last("local").isEmpty());
        backend->receive({{"event","modelSetup"},{"model","htdemucs"},
                          {"value",QVariantMap{{"stage","weights"},{"received",125},{"total",500}}}});
        QTRY_COMPARE(dialog->property("fraction").toDouble(),0.25);
        QTRY_COMPARE(dialog->property("confirmText").toString(),"Stop");
        QVERIFY(click("stemsDialogAccept"));
        QVERIFY(!last("cancelInstall").isEmpty());
        backend->receive({{"event","modelSetupFinished"},{"model","htdemucs"},{"canceled",true}});
        model["downloadBytes"]=200000000;
        scan();
        QTRY_COMPARE(dialog->property("confirmText").toString(),"Download 200 MB");
        QVERIFY(click("stemsDialogAccept"));
        backend->receive({{"event","modelSetup"},{"model","htdemucs"},
                          {"value",QVariantMap{{"stage","verify"},{"received",500},{"total",500}}}});
        QTRY_COMPARE(dialog->property("progressText").toString(),"Verifying files");
        model["ready"]=true;
        scan();
        backend->receive({{"event","modelSetupFinished"},{"model","htdemucs"}});
        QTRY_COMPARE(dialog->property("confirmText").toString(),"Separate");
        QCOMPARE(item("studio")->property("modelId"),music);
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("stemsDialogAccept"));
        QCOMPARE(last("local").value("task").toMap().value("count").toInt(),2);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!modal());
    }
    void auditionStemsSaveAndCancel() {
        const auto open=[&](){QTest::keyClick(window, Qt::Key_S, Qt::ControlModifier|Qt::ShiftModifier);};
        open();
        QTRY_VERIFY(popup("stemsDialog"));
        auto *dialog=window->findChild<QObject *>("stemsDialog");
        QVERIFY(click("stemMode2"));
        QVERIFY(click("stemsDialogAccept"));
        const auto msg=last("local");
        const auto task=msg.value("task").toMap();
        QCOMPARE(task.value("count").toInt(),2);
        QCOMPARE(task.value("id").toInt(),1);
        const auto token=msg.value("token");
        backend->receive({{"event","localProgress"},{"token",token},{"stage","cuda"},{"progress",0.4}});
        QTRY_COMPARE(dialog->property("progress").toDouble(),0.4);
        auto a=tracks["tracks"].toList().at(1).toMap();
        auto b=a;
        a["stem"]="vocals";
        b["stem"]="accompaniment";
        backend->receive({{"event","localResult"},{"token",token},{"value",QVariantMap{{"tracks",QVariantList{a,b}}}}});
        QTRY_VERIFY(item("stemPlay2"));
        QTest::qWait(60);
        QVERIFY(click("stemPlay1"));
        QTRY_VERIFY(dialog->property("playing").toBool());
        QVERIFY(click("stemPlay2"));
        QTRY_COMPARE(dialog->property("selected").toInt(),2);
        capture("stems");
        QVERIFY(click("stemsDialogAccept"));
        QTRY_COMPARE(last("saveEdit").value("token"), token);
        backend->receive({{"event","audioSaved"},{"token",token},{"value",QVariantMap{{"ids",QVariantList{2,3}}}}});
        QTRY_VERIFY(!modal());
        QVERIFY(last("played").isEmpty());
        open();
        QTRY_VERIFY(popup("stemsDialog"));
        QVERIFY(click("stemsDialogAccept"));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(last("stopLocal").value("token"),last("local").value("token"));
    }
    void stableAudioEditsSectionsWithoutOfferingStyleReference() {
        const QVariantMap stable{{"id","sa3-medium"},{"name","Stable Audio 3 Medium"},
            {"ready",true},{"enabled",true},{"bundled",true},{"min",10},{"max",300},
            {"reference",false},{"section",true},{"maxSection",260}};
        status["models"]=QVariantList{status["models"].toList().first(),stable};
        auto options=status["options"].toMap();
        auto tuning=options["tuning"].toMap();
        tuning["sa3-medium"]=QVariantMap{{"steps",8},{"thinking",false}};
        options["tuning"]=tuning;
        status["options"]=options;
        receive("status",status);
        control(Qt::Key_R);
        QTRY_VERIFY(popup("referenceDialog"));
        auto *ref=window->findChild<QObject *>("referenceDialog");
        QVERIFY(ref->property("modelId").toString().isEmpty());
        QVERIFY(item("referenceModels"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTest::keyClick(window,Qt::Key_T,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("changeDialog"));
        auto *dialog=window->findChild<QObject *>("changeDialog");
        QCOMPARE(dialog->property("modelId").toString(),"sa3-medium");
        QVERIFY(!item("regionVocals")->isEnabled());
        const double duration=dialog->property("duration").toDouble();
        QVERIFY(click("extendToFive"));
        QCOMPARE(dialog->property("added").toDouble()+duration,300.);
        QVERIFY(dialog->property("inserting").toBool());
        QCOMPARE(dialog->property("insertAt").toInt(),400);
        QVERIFY(click("keepEnding"));
        QVERIFY(!dialog->property("inserting").toBool());
        QVERIFY(click("keepEnding"));
        QVERIFY(click("insertAtPlus"));
        QVERIFY(click("changeDialogAccept"));
        const auto result=last("generate").value("recipe").toMap();
        QCOMPARE(result["model"].toString(),"sa3-medium");
        QCOMPARE(result["change"].toMap()["mode"].toString(),"insert");
        QCOMPARE(result["change"].toMap()["at"].toDouble(),40.1);
        QCOMPARE(result["change"].toMap()["seconds"].toDouble()+duration,300.);
        QVERIFY(result["instrumental"].toBool());
        QVERIFY(!result["settings"].toMap()["thinking"].toBool());
    }

    void stableAudioKeepsInstrumentalDrafts() {
        auto models=status["models"].toList();
        models<<QVariantMap{{"id","sa3-medium"},{"name","Stable Audio 3 Medium"},
            {"ready",true},{"enabled",true},{"bundled",true},{"min",10},{"max",300},{"reference",false}};
        status["models"]=models;
        receive("status",status);
        auto *studio=item("studio");
        studio->setProperty("seconds",600);
        studio->setProperty("lyrics","Saved words");
        studio->setProperty("prompt","Progressive house, 124 BPM");
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Stable Audio 3 Medium"));
        QTRY_COMPARE(studio->property("modelId").toString(),"sa3-medium");
        QCOMPARE(studio->property("seconds").toInt(),300);
        control(Qt::Key_L);
        QTRY_VERIFY(popup("lyricsDialog"));
        QVERIFY(!item("withVocals")->isEnabled());
        QVERIFY(click("lyricsDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("lyrics").toString(),"Saved words");
        control(Qt::Key_Return);
        QTRY_COMPARE(last("generate")["recipe"].toMap()["model"].toString(),"sa3-medium");
        QVERIFY(last("generate")["recipe"].toMap()["instrumental"].toBool());
    }

    void enhanceLocallyWithStudioControls(){
        window->resize(1360,888);
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Gemma 4 E4B"},{"id","gemma-4-e4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Neutrino-2"},{"id","neutrino-2"},{"ready",false},{"titles",true}}
        }}};
        receive("status",status);
        auto *studio=item("studio");
        const QString original="Late-night house on a ferry, electric piano and a soft 909 kick";
        studio->setProperty("title","Across the Sound");
        studio->setProperty("prompt",original);
        studio->setProperty("genre","Deep House");
        studio->setProperty("seconds",180);
        studio->setProperty("bpm",123);
        studio->setProperty("keyName","D minor");
        studio->setProperty("seed","41");
        QTest::qWait(80);
        capture("studio-enhance");
        QVERIFY(click("enhance"));
        QTRY_VERIFY(popup("assistDialog"));
        auto job=last("local");
        QCOMPARE(job["task"].toMap()["kind"].toString(),"enhance");
        auto request=job["task"].toMap()["request"].toMap();
        QCOMPARE(request["prompt"],original);
        QCOMPARE(request["writer"].toString(),"qwen3-4b");
        QCOMPARE(request.size(),3);
        auto target=request["target"].toMap();
        QCOMPARE(target["model"].toString(),"flash");
        QCOMPARE(target["genre"].toString(),"Deep House");
        QCOMPARE(target["bpm"].toInt(),123);
        QCOMPARE(target["seconds"].toInt(),180);
        QCOMPARE(target["key"].toString(),"D minor");
        QVERIFY(target["instrumental"].toBool());
        QVERIFY(!target.contains("title")&&!target.contains("seed"));
        QVERIFY(item("enhanceTarget")->property("text").toString().contains("Flash"));
        QVERIFY(!item("assistantModel")->isEnabled());
        capture("prompt-working");
        const QString improved="123 BPM. Electric piano melody with a soft 909 kick, driving a late-night house groove in D minor. The melody builds with layered synth pads and a steady hi-hat, transitioning into a richer synth line and a deeper bassline. The track ends with a clean, sustained piano note and a fading kick.";
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{{"caption",improved},{"captionLimit",4096},{"bpm",123}}}});
        QTRY_VERIFY(item("suggestionInput"));
        QVERIFY(!item("applyTempo")&&!item("detailChange"));
        QCOMPARE(studio->property("prompt").toString(),original);
        capture("prompt-review");
        QVERIFY(click("assistantModel"));
        QTRY_VERIFY(popup("options"));
        const auto writers=item("assistantModel")->property("items").value<QJSValue>().toVariant().toList();
        QVERIFY(!writers.isEmpty());
        for(const auto &writer:writers)
            QVERIFY(writer.toMap()["key"].toString()!="neutrino-2");
        QVERIFY(clickOption("Gemma 4 E4B"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("assistDialogExtra"));
        auto next=last("local");
        QCOMPARE(next["task"].toMap()["request"].toMap()["writer"].toString(),"gemma-4-e4b");
        QCOMPARE(next["task"].toMap()["request"].toMap()["prompt"].toString(),original);
        QVERIFY(next["token"]!=job["token"]);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(last("stopLocal")["token"],next["token"]);
        backend->receive({{"event","localResult"},{"token",next["token"]},{"value",QVariantMap{{"caption","Too late"}}}});
        QCOMPARE(studio->property("prompt").toString(),original);
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        job=last("local");
        QCOMPARE(job["task"].toMap()["request"].toMap()["writer"].toString(),"qwen3-4b");
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{{"caption",improved},{"captionLimit",4096}}}});
        QTRY_VERIFY(item("suggestionInput"));
        item("suggestionInput")->setProperty("text",improved+" Keep the tail short.");
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("prompt").toString(),improved+" Keep the tail short.");
        QCOMPARE(studio->property("title").toString(),"Across the Sound");
        QCOMPARE(studio->property("keyName").toString(),"D minor");
        QCOMPARE(studio->property("seed").toString(),"41");
        QTRY_VERIFY(item("noticeAction"));
        QVERIFY(click("noticeAction"));
        QTRY_COMPARE(studio->property("prompt").toString(),original);
        QCOMPARE(studio->property("bpm").toInt(),123);
        QCOMPARE(studio->property("keyName").toString(),"D minor");
        QVERIFY(last("generate").isEmpty());
    }

    void separatePromptAndTitlePreferences(){
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{
            QVariantMap{{"name","Gemma 4 E4B"},{"id","gemma-4-e4b"},{"ready",true},{"titles",true}},
            QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",true},{"titles",true}}
        }}};
        receive("status",status);
        receive("draft",QVariantMap{{"recipe",recipe},{"titleWriter",QVariantMap{{"writer","gemma-4-e4b"}}}});
        QTRY_COMPARE(item("studio")->property("prompt").toString(),recipe["prompt"].toString());
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        const auto first=last("local");
        QCOMPARE(first["task"].toMap()["request"].toMap()["writer"].toString(),"gemma-4-e4b");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("promptSettings"));
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(click("assistantModel"));
        QTRY_VERIFY(popup("options"));
        capture("prompt-writer");
        QVERIFY(clickOption("Qwen3 4B"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("assistDialogAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        auto saved=last("draft")["value"].toMap();
        QCOMPARE(saved["titleWriter"].toMap()["writer"].toString(),"gemma-4-e4b");
        QCOMPARE(saved["promptWriter"].toMap()["writer"].toString(),"qwen3-4b");
        QCOMPARE(first["token"],last("local")["token"]);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        receive("draft",saved);
        QVERIFY(click("enhance"));
        QTRY_VERIFY(popup("assistDialog"));
        QCOMPARE(last("local")["task"].toMap()["request"].toMap()["writer"].toString(),"qwen3-4b");
        QVERIFY(last("generate").isEmpty());
    }

    void promptCloudConsentAndPrivateFields(){
        enableCloud();
        account("openrouter");
        auto song=recipe;
        song["model"]="lyria-4";song["instrumental"]=false;
        song["lyrics"]="Private chorus 🎙";
        song["reference"]=QVariantMap{{"path","/private/source.wav"},{"title","Private recording"}};
        receive("draft",QVariantMap{{"recipe",song},{"titleWriter",QVariantMap{{"writer","openrouter"},{"model","provider/writer"}}}});
        QTRY_COMPARE(item("studio")->property("modelId").toString(),"lyria-4");
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty()&&last("generate").isEmpty());
        QCOMPARE(item("chooseWriter")->property("text").toString(),"provider/writer");
        QCOMPARE(item("assistDialogAccept")->property("text").toString(),"Send to OpenRouter");
        capture("prompt-cloud");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("enhance"));
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("assistDialogAccept"));
        const auto call=last("local");
        const auto r=call["task"].toMap()["request"].toMap();
        QCOMPARE(r["writer"].toString(),"openrouter");
        QCOMPARE(r["model"].toString(),"provider/writer");
        QVERIFY(r["allow_cloud"].toBool());
        const auto t=r["target"].toMap();
        QCOMPARE(t["model"].toString(),"lyria-4");
        QVERIFY(!t["instrumental"].toBool());
        QCOMPARE(t["lyric_chars"].toInt(),song["lyrics"].toString().toUcs4().size());
        const auto payload=QJsonDocument::fromVariant(call).toJson();
        QVERIFY(!payload.contains("source.wav")&&!payload.contains("Private")&&!payload.contains("lyrics"));
        backend->receive({{"event","localResult"},{"token",call["token"]},{"error","Out of credits"}});
        QTRY_VERIFY(item("writingIssue"));
        QTest::qWait(120);
        QCOMPARE(call["token"],last("local")["token"]);
        QCOMPARE(item("studio")->property("prompt").toString(),song["prompt"].toString());
        QVERIFY(last("generate").isEmpty());
    }

    void promptLengthAndSetup(){
        status["assistant"]=QVariantMap{};
        auto qwen=QVariantMap{{"name","Qwen3 4B"},{"id","qwen3-4b"},{"ready",false},{"titles",true},
            {"downloadBytes",2497280256LL},{"license","Example license"},{"url","https://huggingface.co/"}};
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{qwen}}};
        receive("status",status);
        item("studio")->setProperty("prompt","A warm electric piano, brushed drums");
        item("studio")->setProperty("modelId","turbo");
        item("studio")->setProperty("genre","Jazz");
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        QCOMPARE(item("assistDialogAccept")->property("text").toString(),"Set up");
        capture("prompt-setup");
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("confirmAccept"));
        const auto setup=last("local");
        const auto payload=setup["task"].toMap()["request"].toMap();
        QCOMPARE(payload["action"].toString(),"installWriter");
        QCOMPARE(payload["model"].toString(),"qwen3-4b");
        backend->receive({{"event","localResult"},{"token",setup["token"]},{"value",QVariantMap{}}});
        qwen["ready"]=true;
        status["podcast"]=QVariantMap{{"localWriters",QVariantList{qwen}}};
        receive("status",status);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTRY_COMPARE(item("assistDialogAccept")->property("text").toString(),"Enhance prompt");
        QVERIFY(click("assistDialogAccept"));
        auto job=last("local");
        const QString caption=QString("Warm electric piano. ").repeated(30);
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{{"caption",caption},{"captionLimit",511}}}});
        QTRY_VERIFY(item("fitSuggestion"));
        QVERIFY(!item("assistDialogAccept")->isEnabled());
        auto *dialog=window->findChild<QObject *>("assistDialog");
        QCOMPARE(dialog->property("limit").toInt(),505);
        QVERIFY(click("fitSuggestion"));
        QTRY_VERIFY(item("assistDialogAccept")->isEnabled());
        // The last word that fits is the only genre mention. Finishing at
        // a sentence boundary must also leave room to restore "Jazz, ".
        item("suggestionInput")->setProperty("text",QString("Piano").repeated(101)+". Jazz continues.");
        QTRY_COMPARE(dialog->property("limit").toInt(),511);
        QVERIFY(click("fitSuggestion"));
        QTRY_COMPARE(dialog->property("limit").toInt(),505);
        QTRY_VERIFY(item("assistDialogAccept")->isEnabled());
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(item("studio")->property("prompt").toString().size()<=505);
    }

    void compactPromptAndUnicode(){
        window->resize(600,440);
        auto *studio=item("studio");
        studio->setProperty("prompt","Starlight over the sea");
        studio->setProperty("genre","Ambient");
        QTest::qWait(120);
        auto checkBar=[&](){
            for(const char *button:{"enhance","enhanceOptions","lyrics","reference","savePrompt"}){
                auto *action=item(button);
                QVERIFY2(action&&action->isEnabled(),button);
                const auto rect=action->mapRectToItem(studio,action->boundingRect());
                QVERIFY2(rect.width()>=14&&studio->boundingRect().contains(rect),button);
            }
        };
        checkBar();
        capture("prompt-compact");
        QVERIFY(click("enhanceOptions"));
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        capture("prompt-compact-settings");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("enhance"));
        QTRY_VERIFY(popup("assistDialog"));
        const auto job=last("local");
        const QString caption=QString("🌊").repeated(30);
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{{"caption",caption},{"captionLimit",34}}}});
        QTRY_VERIFY(item("fitSuggestion"));
        auto *dialog=window->findChild<QObject *>("assistDialog");
        QCOMPARE(dialog->property("size").toInt(),30);
        QCOMPARE(dialog->property("limit").toInt(),25);
        QCOMPARE(dialog->property("size").toInt(),caption.toUcs4().size());
        capture("prompt-compact-review");
        QVERIFY(click("fitSuggestion"));
        QTRY_COMPARE(item("suggestionInput")->property("text").toString(),QString("🌊").repeated(25));
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("prompt").toString(),QString("🌊").repeated(25));
        QVERIFY(last("generate").isEmpty());
    }

    void noAutomaticEnhanceOfEmptyOrBusyDraft(){
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        QVERIFY(!item("assistDialogAccept")->isEnabled());
        QVERIFY(click("ideaInput"));
        type("river at sunset");
        QTRY_VERIFY(item("assistDialogAccept")->isEnabled());
        QVERIFY(last("local").isEmpty());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        auto *studio=item("studio");
        studio->setProperty("prompt","rain on glass");
        const QVariantMap job{{"id",9},{"state","running"},{"progress",0.25},{"stage","diffusion"},{"total",1},{"number",1},{"recipe",recipe}};
        receive("queue",QVariantMap{{"jobs",QVariantList{job}},{"paused",false}});
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        QTRY_VERIFY(item("writingIssue"));
        QVERIFY(!item("assistDialogAccept")->isEnabled());
        receive("queue",QVariantMap{{"jobs",QVariantList{}},{"paused",false}});
        QTRY_VERIFY(item("assistDialogAccept")->isEnabled());
        QVERIFY(last("local").isEmpty());
        QVERIFY(click("assistDialogAccept"));
        QVERIFY(!last("local").isEmpty());
        QVERIFY(last("generate").isEmpty());
    }

    void writingSuggestionWarnsOnStyleChange() {
        const QString prompt="Melodic progressive house, 124 BPM, 909 drums";
        auto *studio=item("studio");
        studio->setProperty("prompt",prompt);
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QTRY_VERIFY(!last("local").isEmpty());
        QVERIFY(!item("assistDialogAccept")->isEnabled());
        backend->receive({{"event","localResult"},{"token",last("local")["token"]},{"value",QVariantMap{
            {"caption","Bright synth pop at 124 BPM"},{"bpm",124},{"key","A minor"}}}});
        QTRY_VERIFY(item("styleChange"));
        QVERIFY(item("styleChange")->property("text").toString().contains("Progressive House"));
        QCOMPARE(studio->property("prompt").toString(),prompt);
        QTRY_VERIFY(item("detailChange"));
        QVERIFY(item("detailChange")->property("text").toString().contains("909"));
        item("suggestionInput")->setProperty("text","Bright progressive house at 124 BPM");
        QTRY_VERIFY(!item("styleChange"));
        QVERIFY(click("assistDialogAccept"));
        QTRY_COMPARE(studio->property("prompt").toString(),"Bright progressive house at 124 BPM");
        QTRY_VERIFY(!modal());
        studio->setProperty("prompt","A later idea");
        QTRY_VERIFY(item("noticeAction"));
        QVERIFY(click("noticeAction"));
        QCOMPARE(studio->property("prompt").toString(),"A later idea");
    }

    void writingSuggestionIsExplicitAndLyricsCanMove() {
        auto *studio=item("studio");
        QVERIFY(click("promptInput"));
        type("evening folk");
        const auto before=studio->property("prompt").toString();
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QTRY_VERIFY(!last("local").isEmpty());
        const auto job=last("local");
        QCOMPARE(job.value("task").toMap().value("kind").toString(),"enhance");
        const auto request=job["task"].toMap()["request"].toMap();
        QCOMPARE(request["writer"].toString(),"5hz-small");
        QCOMPARE(request["prompt"].toString(),before);
        QVERIFY(!request.contains("allow_cloud"));
        QCOMPARE(request["target"].toMap()["model"].toString(),"flash");
        const QString amended="Quiet plucked folk guitar and a soft cello, slowly opening into a bright chorus.";
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{
            {"caption",amended},{"bpm",95},{"key","D major"}}}});
        QTRY_VERIFY(item("applyTempo"));
        QTest::qWait(50);
        QCOMPARE(studio->property("prompt").toString(),before);
        QVERIFY(click("applyTempo"));
        capture("enhance");
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("prompt").toString(),amended);
        QCOMPARE(studio->property("bpm").toInt(),95);
        QVERIFY(studio->property("keyName").toString().isEmpty());
        QTRY_VERIFY(item("noticeAction"));
        QVERIFY(click("noticeAction"));
        QCOMPARE(studio->property("prompt").toString(),before);
        QCOMPARE(studio->property("bpm").toInt(),0);
        control(Qt::Key_L);
        QTRY_VERIFY(popup("lyricsDialog"));
        QVERIFY(click("withVocals"));
        QTest::qWait(60);
        QVERIFY(click("draftWords"));
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(click("assistDialogAccept"));
        auto next=last("local");
        QVERIFY(next["task"].toMap().value("draft").toBool());
        backend->receive({{"event","localResult"},{"token",next["token"]},{"value",QVariantMap{
            {"caption","Folk"},{"lyrics","[Intro]\nA\n\n[Verse]\nB"}}}});
        QTRY_VERIFY(item("suggestionInput"));
        QTest::qWait(45);
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!item("assistDialogAccept"));
        QVERIFY(click("wordsInput"));
        control(Qt::Key_End);
        QVERIFY(click("sectionUp"));
        QVERIFY(click("lyricsDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("lyrics").toString(),"[Verse]\nB\n\n[Intro]\nA");
    }
    void genreAndMoodSuggestionsAreEditable() {
        QTest::keyClick(window,Qt::Key_J,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(click("assistDialogAccept"));
        auto request=last("local");
        QCOMPARE(request["task"].toMap().value("kind").toString(),"suggest");
        QCOMPARE(request["task"].toMap().value("id").toInt(),1);
        backend->receive({{"event","localResult"},{"token",request["token"]},{"value",QVariantMap{
            {"caption","Warm folk song with a gentle piano."},{"genre","Folk"},{"tags",QVariantList{"Warm","gentle","piano"}}}}});
        QTRY_VERIFY(item("applyGenre"));
        QTest::qWait(55);
        capture("suggest");
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!item("assistDialogAccept"));
        QVERIFY(last("edit").isEmpty());
        QCOMPARE(item("editGenre")->property("text").toString(),"Electronic");
        QCOMPARE(item("editTags")->property("text").toString(),"warm, slow, gentle, piano");
        QVERIFY(click("editorAccept"));
        QTRY_COMPARE(last("edit").value("fields").toMap().value("tags").toString(),"warm, slow, gentle, piano");
    }
    void editListeningCurve() {
        QVERIFY(click("playerEq"));
        QTRY_VERIFY(popup("equalizerDialog"));
        QVERIFY(!item("eqSwitch")->property("on").toBool());
        QVERIFY(click("eqNext"));
        QCOMPARE(item("eqPreset")->property("text").toString(),"Bass boost");
        QVERIFY(item("eqSwitch")->property("on").toBool());
        QCOMPARE(item("eqBand1")->property("value").toInt(),5);
        QCOMPARE(item("eqBand0")->property("value").toInt(),-3);
        QVERIFY(click("eqPreset"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Club"));
        QTRY_COMPARE(item("eqPreset")->property("text").toString(),"Club");
        auto *fader=item("eqBand4");
        QVERIFY(fader);
        fader->forceActiveFocus();
        for(int i=0;i<3;i++)QTest::keyClick(window,Qt::Key_Up);
        QCOMPARE(fader->property("value").toInt(),3);
        QCOMPARE(item("eqPreset")->property("text").toString(),"Custom");
        capture("equalizer");
        QVERIFY(click("eqReset"));
        QCOMPARE(fader->property("value").toInt(),0);
        QVERIFY(click("eqPrev"));
        QCOMPARE(fader->property("value").toInt(),3);
        QTRY_COMPARE(last("draft")["value"].toMap()["listening"].toMap()["preset"].toString(),"custom");
        const auto saved=last("draft")["value"].toMap();
        QVERIFY(click("eqSwitch"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        receive("draft",QVariantMap{{"listening",QVariantMap{{"preset","missing"},{"enabled","yes"},
            {"custom",QVariantList{77}},{"trim",88}}}});
        QTest::keyClick(window,Qt::Key_E,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(popup("equalizerDialog"));
        QCOMPARE(item("eqPreset")->property("text").toString(),"Flat");
        QVERIFY(!item("eqSwitch")->property("on").toBool());
        receive("draft",saved);
        QCOMPARE(item("eqPreset")->property("text").toString(),"Custom");
        QCOMPARE(item("eqBand4")->property("value").toInt(),3);
        item("eqBand4")->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_0);
        QCOMPARE(item("eqBand4")->property("value").toInt(),0);
        const QPoint upper=fader->mapToScene(QPointF(fader->width()*.5,fader->height()*.25)).toPoint();
        QTest::mouseClick(window,Qt::LeftButton,Qt::NoModifier,upper);
        QVERIFY(fader->property("value").toInt()>0);
        QTest::mouseDClick(window,Qt::LeftButton,Qt::NoModifier,upper);
        QTRY_COMPARE_WITH_TIMEOUT(fader->property("value").toInt(),0,600);
        QTest::keyClick(window,Qt::Key_E,Qt::ControlModifier|Qt::AltModifier);
        QTRY_VERIFY(!modal());
    }

    void partialBroadcastProfilesCanRetry() {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto file=temp.filePath("profiles");
        const auto respond=[&](const QByteArray &response){
            QFile worker(file);
            QVERIFY(worker.open(QIODevice::WriteOnly|QIODevice::Truncate));
            QVERIFY(worker.write("#!/bin/sh\nread -r request\necho '"+response+"'\n")>0);
            QVERIFY(worker.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner));
        };
        Broadcast air(nullptr,nullptr,file);
        respond(R"({"unavailable":true,"profiles":[{"service":"icecast","endpoint":"first"}]})");
        air.loadProfiles();
        QTRY_VERIFY(!air.loading());
        QVERIFY(air.channels()[0]->remembered());
        QVERIFY(air.keyringUnavailable());
        respond(R"({"saved":true})");
        air.channels()[1]->configure("session","","test-only",false);
        QTRY_VERIFY(!air.channels()[1]->busy());
        QVERIFY(air.channels()[1]->selected());
        respond(R"({"unavailable":false,"profiles":[{"service":"youtube","endpoint":"stored"},{"service":"x","endpoint":"last"}]})");
        air.loadProfiles(true);
        QTRY_VERIFY(!air.loading());
        QVERIFY(!air.keyringUnavailable());
        QCOMPARE(air.channels()[0]->endpoint(),"first");
        QCOMPARE(air.channels()[1]->endpoint(),"session");
        QVERIFY(!air.channels()[1]->remembered());
        QCOMPARE(air.channels()[2]->endpoint(),"last");
        QVERIFY(air.channels()[2]->remembered());
    }

    void broadcastPreviewFits() {
        auto *feed=backend->broadcast()->feed();
        control(Qt::Key_9);
        page("broadcast");
        QTRY_VERIFY(feed->ready());
        auto *desk=item("broadcastPage");
        auto *preview=item("broadcastPreview");
        QVERIFY(desk && preview);
        for(const QSize &size:QList<QSize>{{1650,548},{600,440},{740,580},{640,920},{1380,900}}){
            window->resize(size);
            QTest::qWait(60);
            const QString dimensions=QString("%1x%2").arg(size.width()).arg(size.height());
            for(const auto *name:{"broadcastPreview","broadcastSourceparty","broadcastSourcevideo","broadcastSourcearea",
                                  "broadcastZoomOut","broadcastZoomIn","broadcastFit"}){
                auto *part=item(name);
                QVERIFY(part && !part->size().isEmpty());
                QVERIFY2(desk->boundingRect().contains(part->mapRectToItem(desk,part->boundingRect())),
                         qPrintable(dimensions+" "+name));
            }
            QVERIFY(qAbs(preview->height()-preview->width()*9/16)<=1);
            capture("broadcast-fit-"+dimensions);
        }
        QCOMPARE(feed->image().size(),QSize(960,540));
        // Check the sharing row without opening a desktop portal. An expanded
        // soundboard must never sit between the picture and Stop sharing.
        QVERIFY(click("broadcastSourcescreen"));
        QTRY_VERIFY(item("broadcastSharingControls") && item("voiceDrops"));
        auto *sharing = item("broadcastSharingControls");
        auto *pads = item("voiceDrops");
        window->resize(1650,548);
        QTRY_VERIFY(desk->height()<548);
        QTRY_VERIFY(sharing->height()>0 && desk->boundingRect().contains(
            sharing->mapRectToItem(desk,sharing->boundingRect())));
        QTRY_VERIFY(sharing->mapToItem(desk,QPointF(0,sharing->height())).y()
                    <= pads->mapToItem(desk,QPointF()).y());
    }

    void broadcastPreviewZoom() {
        auto *feed=backend->broadcast()->feed();
        control(Qt::Key_9);
        page("broadcast");
        QVERIFY(click("broadcastSourcecover"));
        QTRY_VERIFY(feed->ready());
        auto *preview=item("broadcastPreview");
        auto *picture=item("broadcastPicture");
        QVERIFY(preview && picture);
        // Exercise the encoder's frame size locally without connecting to a service.
        QVERIFY(feed->setOnAir(720));
        QTest::qWait(200);
        const auto frame=feed->image();
        QCOMPARE(frame.size(),QSize(1280,720));
        const auto fit=preview->size();
        for(int i=0;i<2;i++)QVERIFY(click("broadcastZoomOut"));
        QTRY_VERIFY(!item("broadcastZoomOut")->isEnabled());
        QVERIFY(qAbs(preview->width()-fit.width()/2)<=1);
        QCOMPARE(picture->size(),preview->size());
        QVERIFY(click("broadcastFit"));
        QTRY_COMPARE(preview->size(),fit);
        for(int i=0;i<4;i++)QVERIFY(click("broadcastZoomIn"));
        QTRY_VERIFY(!item("broadcastZoomIn")->isEnabled());
        QCOMPARE(preview->size(),fit);
        QCOMPARE(picture->size(),fit*2);
        const auto offset=picture->position();
        QVERIFY(offset.x()<0 && offset.y()<0);
        const auto point=preview->mapToScene(preview->boundingRect().center()).toPoint();
        QTest::mousePress(window,Qt::LeftButton,{},point);
        QTest::mouseMove(window,point+QPoint(20,15),30);
        QTest::mouseMove(window,point+QPoint(80,60),30);
        QTest::mouseRelease(window,Qt::LeftButton,{},point+QPoint(80,60));
        QTRY_VERIFY(picture->x()>offset.x() && picture->y()>offset.y());
        QVERIFY(picture->mapRectToItem(preview,picture->boundingRect()).contains(preview->boundingRect()));
        capture("broadcast-zoom");
        QCOMPARE(feed->image(),frame);
        QVERIFY(click("broadcastFit"));
        QTRY_COMPARE(picture->size(),fit);
        QCOMPARE(picture->position(),QPointF());
        QVERIFY(feed->setOnAir(0));
        QVERIFY(click("broadcastZoomIn"));
        QVERIFY(click("broadcastSourcescreen"));
        QTRY_COMPARE(preview->property("zoom").toInt(),100);
        QVERIFY(!item("broadcastZoomIn"));
    }

    void createVoiceOver(){
        voiceFixture();
        window->resize(1320,905);
        control(Qt::Key_9);
        page("broadcast");
        QVERIFY(click("newDrop"));
        QTRY_VERIFY(popup("voiceStudio"));
        QVERIFY(click("dropEngine"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Qwen3-TTS"));
        QTRY_VERIFY(item("dropSpeaker")->property("value").toString()=="aiden");
        QVERIFY(click("dropTitle"));
        type("Night Radio");
        QVERIFY(click("dropWords"));
        type("You are listening to Night Radio.");
        QVERIFY(click("dropPlaylist"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Morning"));
        QTRY_VERIFY(!popup("options"));
        capture("voice-create");
        QVERIFY(click("voiceStudioAccept"));
        const auto sampleCall=last("local");
        const auto request=sampleCall["task"].toMap()["request"].toMap();
        QCOMPARE(request["action"].toString(),"sample");
        QCOMPARE(request["text"].toString(),"You are listening to Night Radio.");
        QCOMPARE(request["host"].toMap()["engine"].toString(),"qwen");
        const auto take=tracks["tracks"].toList().at(6).toMap();
        backend->receive({{"event","localResult"},{"token",sampleCall["token"]},{"value",QVariantMap{{"track",take}}}});
        QTRY_VERIFY(item("listenDrop"));
        QCOMPARE(backend->broadcast()->voiceId(),0);
        QCOMPARE(item("listenDrop")->property("text").toString(),"Unmute preview");
        auto *desk=item("broadcastPage");
        QVERIFY(desk);
        const double monitor=desk->property("monitorLevel").toDouble();
        QTest::qWait(130); // let the modal resize from the editor to the shorter preview
        QVERIFY(item("player")->property("unmuted").toDouble()>0);
        QVERIFY(click("listenDrop"));
        QTRY_COMPARE(item("listenDrop")->property("text").toString(),"Preview in headphones");
        QVERIFY(item("player")->property("volume").toDouble()>0);
        QCOMPARE(desk->property("monitorLevel").toDouble(),monitor);
        QCOMPARE(backend->broadcast()->voiceId(),0);
        QVERIFY(click("listenDrop"));
        QTRY_VERIFY(backend->broadcast()->privateVoice());
        QVERIFY(click("listenDrop"));
        QTRY_COMPARE(backend->broadcast()->voiceId(),0);
        QVERIFY(click("listenDrop"));
        QTRY_VERIFY(backend->broadcast()->privateVoice());
        QCOMPARE(desk->property("monitorLevel").toDouble(),monitor);
        capture("voice-save");
        QVERIFY(click("voiceStudioAccept"));
        QCOMPARE(backend->broadcast()->voiceId(),0);
        const auto save=last("local");
        const auto task=save["task"].toMap()["request"].toMap();
        QCOMPARE(task["action"].toString(),"saveVoice");
        QCOMPARE(task["previewToken"],sampleCall["token"]);
        QCOMPARE(task["title"].toString(),"Night Radio");
        QCOMPARE(task["playlist"].toInt(),7);
        QVERIFY(!task.contains("path"));
        backend->receive({{"event","localResult"},{"token",save["token"]},{"value",
            QVariantMap{{"track",take},{"id",7},{"savedVoice",true}}}});
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(savedPads().value(0).toInt(),7);
        QVERIFY(item("padMenu0"));
        // Promote the exact take from Podcast without a second sample call.
        control(Qt::Key_0);page("podcast");
        QVERIFY(click("podcastTab1"));
        QTRY_VERIFY(item("previewHost0"));
        QVERIFY(click("previewHost0"));
        const auto token=last("local")["token"];
        backend->receive({{"event","localResult"},{"token",token},{"value",QVariantMap{{"track",take}}}});
        QTRY_COMPARE(item("podcastVoiceOver")->property("hint").toString(),"Save voice-over");
        QVERIFY(click("podcastVoiceOver"));
        QTRY_VERIFY(popup("voiceStudio"));
        QVERIFY(item("listenDrop"));
        QVERIFY(last("closeEdit")["token"]!=token);
        QVERIFY(click("voiceStudioAccept"));
        const auto fromPodcast=last("local");
        QCOMPARE(fromPodcast["task"].toMap()["request"].toMap()["previewToken"],token);
        backend->receive({{"event","localResult"},{"token",fromPodcast["token"]},{"value",
            QVariantMap{{"track",take},{"id",7},{"savedVoice",true}}}});
        QTRY_VERIFY(!modal());
    }

    void voiceSoundboard(){
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        window->resize(1390,945);
        meterFixture();
        voiceFixture();
        control(Qt::Key_9);
        page("broadcast");
        auto *air=backend->broadcast();
        QVERIFY(click("voiceDrops"));
        QTRY_VERIFY(item("voicePad0"));
        QVERIFY(click("voicePad0"));
        QTRY_VERIFY(popup("voicePicker"));
        QVERIFY(click("dropSearch"));
        type("Station ID");
        QTRY_VERIFY(!item("pickDrop1")&&item("pickDrop0"));
        QVERIFY(click("pickDrop0"));
        QTRY_VERIFY(!modal());
        QCOMPARE(savedPads().value(0).toInt(),8);
        QVERIFY(click("selectBoard"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("New soundboard"));
        QTRY_VERIFY(popup("boardName"));
        type("Weekends");
        QVERIFY(click("boardNameAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(savedPads().value(0).toInt(),0);
        QVERIFY(click("selectBoard"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Main"));
        QTRY_VERIFY(!modal());
        QCOMPARE(savedPads().value(0).toInt(),8);
        boardFixture();
        QTRY_VERIFY(item("padMenu5"));
        air->setMusicMuted(true);
        QTRY_VERIFY(item("broadcastPage")->property("padsOnly").toBool());
        QVERIFY(item("broadcastPage")->property("hasAudio").toBool());
        air->setMusicMuted(false);
        QVERIFY(addToShow());
        QVERIFY(click("noticeClose"));
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&air->musicPeak()>.01);
        const auto music=showTrack();
        QVERIFY(click("monitorVolume",.4));
        QVERIFY(click("volume",.5));
        QVERIFY(click("dropMonitor"));
        QVERIFY(click("voicePad0"));
        QTRY_VERIFY(air->voiceId()==7&&air->privateVoice()&&air->voicePosition()>.15);
        QCOMPARE(air->voicePeak(),0.);
        QCOMPARE(air->ducking(),0.);
        QVERIFY(click("dropMonitor"));
        QTRY_COMPARE(air->voiceId(),0);
        QTest::keyClick(window,Qt::Key_2,Qt::AltModifier);
        QTRY_VERIFY(air->voiceId()==8&&!air->privateVoice()&&air->voicePeak()>.02&&air->ducking()==12.);
        QVERIFY(showPlaying()&&showTrack()==music&&!playing());
        capture("voice-drops");
        QTest::keyClick(window,Qt::Key_X,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_COMPARE(air->voiceId(),0);
        QTRY_COMPARE(air->ducking(),0.);
        QVERIFY(click("padMenu4"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("After current track"));
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(showOrder(),QVariantList({1,11}));
        // The spoken slot belongs to Up next, independent of a live drop.
        QVERIFY(click("voicePad1"));
        QTRY_VERIFY(item("stopDrop")->isEnabled());
        QVERIFY(click("stopDrop"));
        QCOMPARE(showOrder(),QVariantList({1,11}));
        QVERIFY(!item("stopDrop")->isEnabled());
        QVERIFY(click("padMenu3"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Clear pad"));
        QTRY_COMPARE(savedPads().value(3).toInt(),0);
        QVERIFY(click("dropVolume",.55));
        QVERIFY(air->voiceGain()<-9);
        connect(translator.get(),&Translator::changed,engine.get(),&QQmlEngine::retranslate);
        QFile lang(temp.filePath("language"));
        for(const auto &language:QStringList{"da","ar","en"}){
            QVERIFY(lang.open(QIODevice::WriteOnly|QIODevice::Truncate));
            lang.write(language.toLatin1());lang.close();
            QTRY_COMPARE(translator->language(),language);
            window->resize(language=="en"?615:1120,805);
            capture("voice-board-"+language);
        }
    }

    void voiceMediaDrag(){
        window->resize(1410,880);
        voiceFixture();
        QVERIFY(click("navMedia"));page("media");
        QVERIFY(click("mediaKind"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Speech"));
        QTRY_VERIFY(!modal()&&item("speechGrip0")&&item("mediaPad3"));
        auto center=[&](const QString &name){
            auto *target=item(name);
            return target->mapToScene({target->width()/2,target->height()/2}).toPoint();
        };
        const auto start=center("speechGrip0"),end=center("mediaPad3");
        const auto id=item("mediaRow0")->property("track").toMap()["id"].toInt();
        QVERIFY(id>0);
        QTest::mousePress(window,Qt::LeftButton,{},start);
        for(int i=1;i<=10;i++)QTest::mouseMove(window,start+(end-start)*i/10,12);
        QTest::mouseRelease(window,Qt::LeftButton,{},end);
        QTRY_COMPARE(savedPads().value(3).toInt(),id);
        QVERIFY(click("mediaCheck1"));
        QVERIFY(click("mediaPad1"));
        QTRY_VERIFY(savedPads().value(1).toInt()!=0);
        capture("voice-media");
        QVERIFY(click("mediaMore2"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Add to soundboard"));
        QTRY_VERIFY(popup("voicePicker"));
        QVERIFY(click("pinPad5"));
        QTRY_VERIFY(!modal()&&savedPads().value(5).toInt()!=0);
        QVERIFY(click("mediaPadMenu5"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Add to playlist"));
        QTRY_VERIFY(popup("addDialog"));
    }

    void voiceBetweenSongs_data(){
        QTest::addColumn<bool>("mix");
        QTest::addColumn<bool>("playlistSpeech");
        QTest::newRow("in order")<<false<<false;
        QTest::newRow("Auto DJ")<<true<<false;
        QTest::newRow("Auto DJ with speech in the playlist")<<true<<true;
    }
    void voiceBetweenSongs(){
        QFETCH(bool,mix);
        QFETCH(bool,playlistSpeech);
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        QCOMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
        const auto song=temp.filePath("handoff-song.flac"),tag=temp.filePath("handoff-tag.flac");
        const auto tone=[](int hz,const QString &file,const QString &length){
            return QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
                QString("sine=frequency=%1:sample_rate=48000").arg(hz),"-ac","2","-t",length,file});
        };
        QCOMPARE(tone(700,song,"7.2"),0);
        QCOMPARE(tone(1500,tag,"1.1"),0);
        auto songs=tracks["tracks"].toList();
        for(int i=0;i<2;++i){
            auto t=songs[i].toMap();
            t["path"]=song;t["duration"]=7.2;
            songs[i]=t;
        }
        tracks["tracks"]=songs;
        voiceFixture(tag,1.1);
        boardFixture();
        voiceLibrary(playlistSpeech?QVariantList{2,7,1}:QVariantList{2,1});
        window->resize(1420,960);
        control(Qt::Key_9);
        page("broadcast");
        auto *air=backend->broadcast();
        QVERIFY(addMorning());
        QVERIFY(!showPlaying()&&!playing());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying());
        QTRY_COMPARE(showTrack(),2);
        if(mix){
            QVERIFY(click("broadcastAutoDj"));
            QTRY_VERIFY(popup("autoDjDialog"));
            QVERIFY(click("autoDjDialogAccept"));
            if(!playlistSpeech)QTRY_COMPARE_WITH_TIMEOUT(air->deck()->dj().value("next").toInt(),2,5000);
            QVERIFY(click("autoDjDialogAccept"));
            QTRY_VERIFY(!modal());
        }
        if(!playlistSpeech){
            QVERIFY(click("padMenu0"));
            QTRY_VERIFY(popup("options"));
            QVERIFY(clickOption("After current track"));
            QTRY_VERIFY(!modal());
            QVERIFY(showPlaying()&&!air->voiceId());
        }
        QCOMPARE(showOrder(),QVariantList({2,7,1}));
        // Both a manual voice insert and unscheduled playlist speech take
        // a full slot, outside Auto DJ and independent of the pad channel.
        QTRY_VERIFY_WITH_TIMEOUT(showTrack()==7&&showPlaying(),9500);
        QVERIFY(!playing()&&!air->voiceId());
        QTRY_VERIFY(air->voicePeak()>.02);
        QTRY_VERIFY(air->musicPeak()<.001);
        QTRY_VERIFY(!air->voiceId()&&showPlaying()&&showTrack()==1);
        QTRY_VERIFY(air->musicPeak()>.01);
    }
    void playlistVoicePlacements(){
        window->resize(1330,902);
        voiceFixture();
        voiceLibrary({7,2,1,8});
        QVERIFY(click("playlist0"));page("playlist");
        QVERIFY(click("playlistVoiceButton"));
        QTRY_VERIFY(popup("playlistVoices"));
        QVERIFY(click("voicePlacement"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Over intro"));
        QTRY_VERIFY(!popup("options")&&item("cueCutSlider"));
        QVERIFY(click("cueCutSlider",.35));
        QVERIFY(click("cueGain",.70));
        QVERIFY(click("playlistVoicesAccept"));
        const auto call=last("voiceCue");
        QCOMPARE(call["list"].toInt(),7);
        auto first=call["cue"].toMap();
        QCOMPARE(first["anchor"].toInt(),2);
        QCOMPARE(first["placement"].toString(),"intro");
        QCOMPARE(first["voice"].toInt(),7);
        QVERIFY(first["gain"].toDouble()<-3&&first["duck"].toDouble()>17);
        first["id"]=18;
        voiceLibrary({7,2,1,8},{first});
        backend->receive({{"event","voiceCueSaved"},{"list",7},{"id",18}});
        QTRY_VERIFY(item("editPlacement0"));
        QVERIFY(click("voicePlacement"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("After track"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("voiceSong"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Night lights"));
        QTRY_VERIFY(!popup("options"));
        QVERIFY(click("playlistVoicesAccept"));
        auto second=last("voiceCue")["cue"].toMap();
        QCOMPARE(second["id"].toInt(),0);
        QCOMPARE(second["voice"].toInt(),7);
        QCOMPARE(second["anchor"].toInt(),1);
        QCOMPARE(second["placement"].toString(),"after");
        second["id"]=19;
        voiceLibrary({7,2,1,8},{first,second});
        backend->receive({{"event","voiceCueSaved"},{"list",7},{"id",19}});
        QTRY_VERIFY(item("editPlacement1"));
        QTest::qWait(80);
        QVERIFY(click("editPlacement0"));
        QTRY_VERIFY(item("cueCutSlider"));
        capture("playlist-voices");
        QVERIFY(click("removePlacement1"));
        QTRY_COMPARE(last("removeVoiceCue")["id"].toInt(),19);
        voiceLibrary({7,2,1,8},{first});
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("playAll"));
        QTRY_VERIFY(playing());
        QCOMPARE(item("player")->property("idNow").toInt(),2);
        QTRY_COMPARE(backend->equalizer()->dj().value("voice").toInt(),7);
        QTRY_COMPARE(item("player")->property("order").toList().size(),3);
        QVERIFY(click("track0Play"));
        QTRY_COMPARE(item("player")->property("idNow").toInt(),7);
        QTRY_VERIFY(playing()&&backend->equalizer()->dj().isEmpty());
        QCOMPARE(item("player")->property("sourcePlaylist").toInt(),0);
    }

    void broadcastQueueWorkflow(){
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        window->resize(1440,990);
        meterFixture();
        voiceFixture();
        boardFixture();
        auto *air=backend->broadcast();
        QVERIFY(click("navBroadcast"));
        auto *desk=item("broadcastPage");
        auto *bar=item("player");
        QVERIFY(showQueue()&&desk&&bar);
        QVERIFY(!showPlaying()&&!playing()&&!showTrack()&&!item("broadcastPlay"));
        QCOMPARE(desk->property("programTitle").toString(),"Nothing playing");
        QTRY_VERIFY(!air->loading());
        QVERIFY(click("broadcastQueueAdd"));
        QTRY_VERIFY(popup("broadcastQueuePicker"));
        QVERIFY(item("broadcastAppend1")&&!item("broadcastAppend7"));
        QVERIFY(click("broadcastQueueSearch"));
        type("dawn");
        QTRY_VERIFY(item("broadcastAppend3")&&!item("broadcastAppend1"));
        QVERIFY(click("broadcastCueToggle"));
        QVERIFY(click("broadcastListen3"));
        QTRY_VERIFY(playing()&&bar->property("position").toDouble()>.12);
        QCOMPARE(bar->property("idNow").toInt(),3);
        QVERIFY(!showPlaying()&&showOrder().isEmpty());
        QCOMPARE(air->musicPeak(),0.);
        QCOMPARE(desk->property("programTitle").toString(),"Nothing playing");
        QVERIFY(click("broadcastBrowseplaylists"));
        QTRY_VERIFY(item("broadcastExpand7"));
        QVERIFY(click("broadcastInspect7"));
        QTRY_VERIFY(item("broadcastAppend2"));
        capture("queue-add");
        QVERIFY(click("broadcastAppend2"));
        QTRY_VERIFY(!modal());
        QCOMPARE(showOrder(),QVariantList({2}));
        QVERIFY(!showPlaying()&&playing());
        QVERIFY(addMorning());
        QCOMPARE(showOrder(),QVariantList({2,2,1}));
        QVERIFY(playing()&&!showTrack());
        QVERIFY(click("broadcastQueueAdd"));
        QTRY_VERIFY(popup("broadcastQueuePicker"));
        QVERIFY(click("broadcastBrowsespeech"));
        QTRY_VERIFY(item("broadcastAppend7")&&!item("broadcastAppend1"));
        QVERIFY(click("broadcastQueueSearch"));
        type("Station ID");
        QTRY_VERIFY(item("broadcastAppend8")&&!item("broadcastAppend7"));
        QVERIFY(click("broadcastAppend8"));
        QTRY_VERIFY(!modal());
        QCOMPARE(showOrder(),QVariantList({2,2,1,8}));
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&air->musicPeak()>.01&&air->deck()->position()>.2);
        QCOMPARE(showTrack(),2);
        QVERIFY(playing());
        const double pos=air->deck()->position();
        QVERIFY(click("broadcastQueueMenu0"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Remove from queue"));
        QTRY_COMPARE(showOrder(),QVariantList({2,1,8}));
        QVERIFY(click("noticeAction"));
        QTRY_COMPARE(showOrder(),QVariantList({2,2,1,8}));
        QVERIFY(click("broadcastQueueMenu2"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Play next"));
        QTRY_COMPARE(showOrder(),QVariantList({2,8,2,1}));
        auto center=[&](const QString &name){
            auto *target=item(name);
            return target->mapToScene({target->width()/2,target->height()/2}).toPoint();
        };
        QTRY_VERIFY(item("broadcastQueueGrip0")&&item("broadcastQueueGrip1"));
        const auto start=center("broadcastQueueGrip0"),end=center("broadcastQueueGrip1");
        QTest::mousePress(window,Qt::LeftButton,{},start);
        for(int i=1;i<=8;i++)QTest::mouseMove(window,start+(end-start)*i/8,12);
        QTest::mouseRelease(window,Qt::LeftButton,{},end);
        QTRY_COMPARE(showOrder(),QVariantList({2,2,8,1}));
        QVERIFY(click("broadcastPreviewItem2"));
        QTRY_VERIFY(playing()&&bar->property("idNow").toInt()==1);
        QVERIFY(click("previewToQueue"));
        QTRY_COMPARE(showOrder(),QVariantList({2,2,8,1,1}));
        QVERIFY(air->deck()->position()>pos);
        QCOMPARE(desk->property("programTitle").toString(),"High tide");
        QVERIFY(click("programDetails"));
        QTRY_VERIFY(!item("streamGain"));
        QVERIFY(click("broadcastQueueMenu0"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Remove from queue"));
        QTRY_COMPARE(showOrder(),QVariantList({2,8,1,1}));
        QVERIFY(click("broadcastQueueMenu2"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Remove from queue"));
        QTRY_COMPARE(showOrder(),QVariantList({2,8,1}));
        QVERIFY(click("previewToQueue"));
        QTRY_COMPARE(showOrder(),QVariantList({2,8,1,1}));
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(click("broadcastQueueClear"));
        QTRY_COMPARE(showOrder(),QVariantList({2}));
        QVERIFY(showPlaying()&&playing()&&!desk->property("loop").toBool());
        QVERIFY(click("noticeAction"));
        QTRY_COMPARE(showOrder(),QVariantList({2,8,1,1}));
        QVERIFY(desk->property("loop").toBool());
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(!showPlaying()&&playing());
        const auto pauseAt=showQueue()->property("position").toDouble();
        QVERIFY(addToShow(4));
        QCOMPARE(showQueue()->property("position").toDouble(),pauseAt);
        QVERIFY(pauseAt>pos);
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&air->deck()->position()>pauseAt+.1);
        QVERIFY(click("broadcastNext"));
        QTRY_VERIFY(showPlaying()&&showTrack()==8&&air->voicePeak()>.02);
        QVERIFY(click("broadcastNext"));
        QTRY_VERIFY(showPlaying()&&showTrack()==1&&air->musicPeak()>.02);
        QCOMPARE(showOrder(),QVariantList({1,1,4}));
        QVERIFY(last("membership").isEmpty()&&last("moveTrack").isEmpty());
        QVERIFY(!air->active()&&playing());
    }

    void broadcastQueueSaved(){
        window->resize(1400,980);
        voiceFixture();
        const QVariantMap cue{{"anchor",2},{"voice",7},{"placement","intro"},{"duck",9},{"gain",-3}};
        voiceLibrary({7,2,1,8},{cue});
        QVERIFY(click("playlist0"));
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Add to broadcast queue"));
        QTRY_VERIFY(!modal());
        QVERIFY(showQueue());
        auto saved=showOrder();
        QCOMPARE(saved.size(),3);
        const auto top=saved[0].toMap();
        QCOMPARE(top.value("id").toInt(),2);
        QCOMPARE(top.value("cues").toList().size(),1);
        QCOMPARE(top.value("cues").toList().first().toMap()["voice"].toInt(),7);
        QCOMPARE(saved.mid(1),QVariantList({1,8}));
        // Editing the underlying list must not rewrite a show already built.
        voiceLibrary({1,3});
        QCOMPARE(showOrder(),saved);
        QVERIFY(click("navBroadcast"));
        QVERIFY(QMetaObject::invokeMethod(window,"saveDraft"));
        auto draft=last("draft")["value"].toMap()["broadcast"].toMap();
        QCOMPARE(draft["queue"].toList(),saved);
        QVERIFY(!QJsonDocument::fromVariant(draft).toJson().contains(temp.path().toUtf8()));
        QVERIFY(click("broadcastQueueClear"));
        QTRY_VERIFY(showOrder().isEmpty());
        auto restore=saved;
        restore<<1<<-1<<99999;
        draft["queue"]=restore;
        receive("draft",QVariantMap{{"broadcast",draft}});
        saved<<1;
        QTRY_COMPARE(showOrder(),saved);
        QVERIFY(!showPlaying()&&!playing()&&!showTrack()&&!backend->broadcast()->active());
        QVERIFY(click("broadcastQueueClear"));
        QVERIFY(click("navMedia"));
        page("media");
        QVERIFY(click("mediaCheck0"));
        QVERIFY(click("mediaCheck1"));
        QVERIFY(click("mediaExtras"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Add to broadcast queue"));
        QTRY_VERIFY(!modal());
        QCOMPARE(showOrder().size(),2);
        QVERIFY(!playing()&&!showPlaying());
    }

    void broadcastQueueBreaks(){
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        window->resize(1440,992);
        meterFixture();
        auto rows=tracks["tracks"].toList();
        auto missing=rows[3].toMap();
        missing["path"]=temp.filePath("missing-queue-audio.flac");
        rows[3]=missing;
        tracks["tracks"]=rows;
        voiceFixture({},2.2);
        voiceLibrary({7,2,1},{QVariantMap{{"voice",7},{"anchor",2},{"placement","before"},{"gain",0},{"duck",12}}});
        QVERIFY(click("navBroadcast"));
        auto *air=backend->broadcast();
        QVERIFY(addToShow(4));
        QVERIFY(addMorning());
        QCOMPARE(showQueue()->property("remaining").toDouble(),188.2);
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(click("broadcastPlay"));
        // Skip a missing file once, even on loop. A scheduled clip follows
        // its anchor, without being inserted as a duplicate queue entry.
        QTRY_VERIFY(showTrack()==2&&showPlaying()&&air->voicePeak()>.01);
        QCOMPARE(showOrder().size(),2);
        QCOMPARE(air->musicPeak(),0.);
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(!showPlaying());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&air->musicPeak()>.01);
        QVERIFY(click("broadcastNext"));
        QTRY_VERIFY(showTrack()==1&&showPlaying());
        QCOMPARE(showOrder().size(),2);
        QCOMPARE(showOrder()[1].toMap()["id"].toInt(),2);
        // Clearing upcoming tracks must also stop looping at this boundary.
        QVERIFY(click("broadcastQueueClear"));
        QVERIFY(click("broadcastTimeline",.995));
        QTRY_VERIFY_WITH_TIMEOUT(!showPlaying()&&showOrder().isEmpty(),2500);
        QVERIFY(!showTrack()&&!playing());
        QVERIFY(addToShow(3));
        QVERIFY(!showPlaying());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&showTrack()==3);
        QVERIFY(addToShow(5));
        // A library refresh removes archived tracks and moves on exactly once.
        rows=tracks["tracks"].toList();
        auto archived=rows[2].toMap();
        auto m=archived["meta"].toMap();
        m["review"]="archive";archived["meta"]=m;rows[2]=archived;
        tracks["tracks"]=rows;receive("library",tracks);
        QTRY_VERIFY(showTrack()==5&&showPlaying());
        QCOMPARE(showOrder(),QVariantList({5}));
    }

    void broadcastQueueLayouts(){
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        window->resize(1400,970);
        meterFixture();
        voiceFixture();
        boardFixture();
        receive("draft",QVariantMap{{"volume",.62},{"broadcast",QVariantMap{
            {"monitorLevel",.32},{"queue",QVariantList{2,1,8,4,5}}}}});
        QVERIFY(click("navBroadcast"));
        auto *desk=item("broadcastPage");
        QTRY_VERIFY(item("broadcastPlay")&&item("broadcastQueueAdd"));
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&showTrack()==2);
        QVERIFY(click("broadcastPreviewItem2"));
        QTRY_VERIFY(playing()&&item("player")->property("idNow").toInt()==4);
        QVERIFY(click("programDetails"));
        QTest::mouseMove(window,QPoint(8,8));
        capture("broadcast-queue");
        connect(translator.get(),&Translator::changed,engine.get(),&QQmlEngine::retranslate);
        QFile lang(temp.filePath("language"));
        for(const auto &language:QStringList{"da","ar","en"}){
            QVERIFY(lang.open(QIODevice::WriteOnly|QIODevice::Truncate));
            lang.write(language.toLatin1());lang.close();
            QTRY_COMPARE(translator->language(),language);
            window->resize(language=="en"?620:1140,790);
            QTest::qWait(80);
            if(desk->property("stacked").toBool()){
                QVERIFY(click("broadcastJump"));
                QTRY_VERIFY(desk->property("atTargets").toBool());
            }
            capture("broadcast-queue-"+language);
            QVERIFY(click("broadcastQueueAdd"));
            QTRY_VERIFY(popup("broadcastQueuePicker"));
            QVERIFY(click("broadcastBrowseplaylists"));
            QVERIFY(click("broadcastExpand7"));
            QTRY_VERIFY(item("broadcastAppend1"));
            capture("broadcast-add-"+language);
            QTest::keyClick(window,Qt::Key_Escape);
            QTRY_VERIFY(!modal());
            QVERIFY(showPlaying()&&playing()&&showTrack()==2);
        }
    }

    void broadcastMixer() {
        auto *air=backend->broadcast();
        auto *bar=item("player");
        QVERIFY(click("navBroadcast"));
        auto *desk=item("broadcastPage");
        QCOMPARE(bar->property("volume").toDouble(),0.);
        QTRY_VERIFY(!air->loading());
        QVERIFY(click("monitorMute"));
        QTRY_COMPARE(desk->property("monitorLevel").toDouble(),.72);
        QCOMPARE(air->streamGain(),0.);
        QVERIFY(!air->streamMuted());
        QVERIFY(click("monitorVolume",.35));
        QVERIFY(std::abs(desk->property("monitorLevel").toDouble()-.35)<.03);
        QVERIFY(click("streamGain",.7));
        QVERIFY(air->streamGain()<-5 && air->streamGain()>-8);
        const auto before=air->streamGain();
        item("streamGain")->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_Right);
        QCOMPARE(air->streamGain(),before+.5);
        const auto trim=air->streamGain();
        const auto volume=desk->property("monitorLevel").toDouble();
        // All integer percentages, including 0 (mute) and 99, must round
        // trip through the positive reduction used in existing settings.
        for(int level=0;level<=100;++level)
            QVERIFY(std::abs(air->musicPercent(air->musicReduction(level))-level)<1e-8);
        auto *music=item("talkDepthSlider");
        auto *readout=item("talkDepthValue");
        QVERIFY(music&&readout);
        QTRY_COMPARE(music->property("value").toDouble(),25.);
        QTRY_COMPARE(readout->property("text").toString(),"25%");
        QVERIFY(click("talkDepthSlider",.01));
        QTRY_COMPARE(air->duckAmount(),AirSettings::silentDepth);
        QTRY_COMPARE(readout->property("text").toString(),"0%");
        QVERIFY(click("talkDepthValue"));
        QCOMPARE(readout->property("text").toString(),"−∞");
        control(Qt::Key_A);type("-3.25");
        QTest::keyClick(window,Qt::Key_Escape);
        QCOMPARE(air->duckAmount(),AirSettings::silentDepth);
        QTRY_COMPARE(readout->property("text").toString(),"0%");
        QVERIFY(click("talkDepthSlider",.99));
        QTRY_COMPARE(air->duckAmount(),0.);
        QTRY_COMPARE(readout->property("text").toString(),"100%");
        music->forceActiveFocus();
        QTest::keyClick(window,Qt::Key_Left);
        QTRY_COMPARE(readout->property("text").toString(),"99%");
        QVERIFY(air->duckAmount()>0&&air->duckAmount()<.1);
        QTest::keyClick(window,Qt::Key_Right);
        QTRY_COMPARE(air->duckAmount(),0.);
        air->setDuckAmount(air->musicReduction(50.));
        QTRY_COMPARE(readout->property("text").toString(),"50%");
        capture("talk-percent");
        QVERIFY(click("talkDepthValue"));
        QCOMPARE(readout->property("text").toString(),"-6.02");
        capture("talk-decibels");
        QTest::keyClick(window,Qt::Key_Return);
        QCOMPARE(air->duckAmount(),air->musicReduction(50.));
        QVERIFY(click("talkDepthValue"));
        control(Qt::Key_A);type("-12");
        QTest::keyClick(window,Qt::Key_Return);
        QCOMPARE(air->duckAmount(),12.);
        QTRY_COMPARE(readout->property("text").toString(),"25%");
        QCOMPARE(air->streamGain(),trim);
        QCOMPARE(desk->property("monitorLevel").toDouble(),volume);
        QVERIFY(!air->lowerMusic());
        QVERIFY(click("streamMute"));
        QVERIFY(air->streamMuted());
        QCOMPARE(desk->property("monitorLevel").toDouble(),volume);
        QCOMPARE(item("broadcastSignalStatus")->property("text").toString(),"Stream muted");
        capture("mixer-muted");
        QVERIFY(click("streamMute"));
        QCOMPARE(air->streamGain(),trim);
        QVERIFY(click("streamLock"));
        QVERIFY(air->locked());
        QVERIFY(!item("streamGain")->isEnabled());
        QVERIFY(!item("streamMute")->isEnabled());
        QVERIFY(click("monitorMute"));
        QCOMPARE(desk->property("monitorLevel").toDouble(),0.);
        QCOMPARE(air->streamGain(),trim);
        QVERIFY(click("broadcastAudioSettings"));
        QTRY_VERIFY(popup("broadcastSound"));
        QVERIFY(!item("streamLeveling")->isEnabled());
        QVERIFY(click("streamReset"));
        QVERIFY(!air->locked());
        QVERIFY(click("streamLeveling"));
        QVERIFY(air->autoLevel());
        capture("mixer-settings");
        QVERIFY(click("streamReset"));
        QCOMPARE(air->streamGain(),0.);
        QVERIFY(click("broadcastSoundAccept"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(last("draft")["value"].toMap()["broadcast"].toMap()["autoLevel"].toBool());
        const auto prefs=last("draft")["value"].toMap()["broadcast"].toMap();
        QCOMPARE(prefs["streamGain"].toDouble(),0.);
        QVERIFY(!prefs.contains("locked") && !prefs.contains("streamMuted"));
        receive("draft",QVariantMap{{"volume",0.0},{"broadcast",QVariantMap{{"streamGain",-4.5},{"autoLevel",true},
                  {"locked",true},{"streamMuted",true}}}});
        QCOMPARE(air->streamGain(),-4.5);
        QVERIFY(air->autoLevel() && !air->locked() && !air->streamMuted());
        QVERIFY(!air->active());
        if(qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED")) {
            meterFixture();
            QVERIFY(addToShow());
            QVERIFY(click("broadcastPlay"));
            QTRY_VERIFY(air->left()>.01 && air->right()>.01);
            QVERIFY(!air->active());
            capture("mixer-preview");
            // Move the live control under a steady test source. The program
            // meter must follow the knob, even with the local monitor muted.
            air->setAutoLevel(false);
            QVERIFY(click("musicDip"));
            QVERIFY(click("talkDepthSlider",.01));
            QTRY_VERIFY(air->ducking()==AirSettings::silentDepth&&air->musicPeak()==0.);
            QVERIFY(click("talkDepthSlider",.99));
            QTRY_VERIFY(air->ducking()==0.&&air->musicPeak()>.1);
            QCOMPARE(air->streamGain(),-4.5);
            QCOMPARE(desk->property("monitorLevel").toDouble(),0.);
            QVERIFY(click("musicDip"));
            QVERIFY(click("navStudio"));
            QTRY_COMPARE(air->left(),0.);
            QVERIFY(showPlaying()&&!playing());
            QCOMPARE(bar->property("volume").toDouble(),0.);
        }
    }

    void broadcastMixerLayouts() {
        auto *air=backend->broadcast();
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(!air->loading());
        air->setLocked(true);
        window->resize(600,440);
        QTRY_VERIFY(item("broadcastJump"));
        QVERIFY(click("broadcastJump"));
        QTRY_VERIFY(item("broadcastPage")->property("atTargets").toBool());
        capture("mixer-compact");
        QVERIFY(click("broadcastAudioSettings"));
        QTRY_VERIFY(popup("broadcastSound"));
        capture("mixer-compact-settings");
        QVERIFY(click("broadcastSoundAccept"));
        QTRY_VERIFY(!modal());
        window->resize(1220,790);
        QVERIFY(QDir(temp.path()).mkpath("theme"));
        QFile colors(temp.filePath("theme/colors.toml"));
        QVERIFY(colors.open(QIODevice::WriteOnly|QIODevice::Truncate));
        colors.write("mode = light\nbackground = #eff1f5\nforeground = #4c4f69\naccent = #7287fd\n");
        colors.close();
        const auto cleanup=qScopeGuard([&]{colors.remove();});
        QTRY_VERIFY(theme->light());
        connect(translator.get(), &Translator::changed, engine.get(), &QQmlEngine::retranslate);
        QFile language(temp.filePath("language"));
        for(const auto &code:QStringList{"da","ar","en"}) {
            QVERIFY(language.open(QIODevice::WriteOnly|QIODevice::Truncate));
            language.write(code.toLatin1());
            language.close();
            QTRY_COMPARE(translator->language(),code);
            if(item("broadcastPage")->property("atTargets").toBool())
                QMetaObject::invokeMethod(item("broadcastPage"),"jumpPanels");
            QTest::qWait(110);
            capture("mixer-"+code);
            QVERIFY(click("streamLock"));
            QVERIFY(!air->locked());
            capture("mixer-unlocked-"+code);
            QVERIFY(click("streamLock"));
            QVERIFY(click("broadcastAudioSettings"));
            QTRY_VERIFY(popup("broadcastSound"));
            capture("mixer-settings-"+code);
            QVERIFY(click("broadcastSoundAccept"));
            QTRY_VERIFY(!modal());
        }
    }

    void broadcastInputs() {
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        QProcess voice,app,second;
        auto stop=qScopeGuard([&]{
            for(auto *proc:{&voice,&app,&second})if(proc->state()!=QProcess::NotRunning) {
                proc->kill();proc->waitForFinished(2000);
            }
        });
        inputFixture(voice,1400,true);
        inputFixture(app,2100);
        auto *air=backend->broadcast();
        auto *inputs=air->inputs();
        auto *mic=inputs->mic(),*desktop=inputs->desktop();
        QVERIFY(!mic->enabled() && !desktop->enabled() && mic->choices().isEmpty());
        meterFixture();
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(!air->loading());
        QVERIFY(click("broadcastInputs"));
        QTRY_VERIFY(popup("inputMixer"));
        QTRY_COMPARE(mic->choices().size(),1);
        QTRY_COMPARE(desktop->choices().size(),2);
        QVERIFY(!inputs->feeds().mic && inputs->feeds().desktop.isEmpty());
        QVERIFY(!item("micEnable")->isEnabled() && !item("desktopEnable")->isEnabled());
        capture("inputs-empty");
        QVERIFY(click("micSource"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Studio microphone"));
        QTRY_VERIFY(!mic->target().isEmpty());
        QVERIFY(click("micEnable"));
        QTRY_VERIFY(mic->enabled() && air->micPeak()>.05 && air->ducking()>11);
        QVERIFY(!playing() && !air->active());
        QTRY_COMPARE(air->spectrum()->levels().size(),40);
        QCOMPARE(item("broadcastPage")->property("programTitle").toString(),"Microphone");
        QVERIFY(backend->spectrum()->levels().isEmpty());
        QVERIFY(click("desktopSource"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Browser"));
        QTRY_VERIFY(!desktop->target().isEmpty());
        QVERIFY(click("desktopEnable"));
        QTRY_VERIFY(desktop->enabled() && air->desktopPeak()>.05);
        QVERIFY(click("micGain",.85));
        QVERIFY(mic->gain()>3 && mic->gain()<7);
        QVERIFY(click("desktopGain",.63));
        QVERIFY(desktop->gain()<-3 && desktop->gain()>-9);
        QVERIFY(click("duckAmountSlider",.5));
        QTRY_COMPARE(air->duckAmount(),air->musicReduction(50.));
        QTRY_COMPARE(air->ducking(),air->duckAmount());
        QVERIFY(click("duckAmountValue"));
        control(Qt::Key_A);
        type("11.5");
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(air->duckAmount(),11.5);
        QVERIFY(click("duckAmountValue"));
        control(Qt::Key_A);
        type("9.5");
        QTest::keyClick(window,Qt::Key_Tab);
        QTRY_COMPARE(air->duckAmount(),9.5);
        QVERIFY(click("duckAmountValue"));
        control(Qt::Key_A);type("-2.5");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(popup("inputMixer"));
        QCOMPARE(air->duckAmount(),9.5);
        const auto *preset=item("duckPreset18");
        QVERIFY(preset);
        QCOMPARE(preset->property("text").toString(),"−18 dB");
        QVERIFY(preset->property("hint").toString().endsWith("13%"));
        QVERIFY(click("duckPreset18"));
        QTRY_COMPARE(air->ducking(),18.);
        QTRY_COMPARE(item("duckAmountValue")->property("text").toString(),"13%");
        QVERIFY(click("duckSensitivity",.82));
        QTRY_VERIFY(air->threshold()<=-46 && air->threshold()>=-49);
        window->resize(1380,1040);
        QVERIFY(click("duckTiming"));
        QTRY_VERIFY(item("duckRelease"));
        QVERIFY(click("duckAttack",.5));
        QVERIFY(air->attack()>=240&&air->attack()<=270);
        QVERIFY(click("duckRelease",.35));
        QVERIFY(air->release()>=1050&&air->release()<=1150);
        air->setAttack(40);
        air->setRelease(600);
        QVERIFY(click("duckTiming"));
        window->resize(1380,900);
        QVERIFY(click("inputMixerAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(addToShow());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(air->musicPeak()>.01);
        // The local monitor must not appear among the desktop choices.
        QCOMPARE(desktop->choices().size(),2);
        capture("inputs-preview");
        QVERIFY(click("broadcastInputs"));
        QTRY_VERIFY(popup("inputMixer"));
        capture("inputs-channels");
        window->resize(600,440);
        capture("inputs-compact");
        window->resize(1380,900);
        QTest::qWait(120);
        QVERIFY(click("autoDuck"));
        QTRY_COMPARE(air->ducking(),0.);
        QVERIFY(click("inputMixerExtra"));
        QTRY_COMPARE(air->ducking(),18.);
        const auto appPeak=air->desktopPeak();
        QVERIFY(click("duckDesktop"));
        QTRY_VERIFY(air->desktopPeak()<appPeak*.15);
        QVERIFY(click("inputMixerAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("musicDip"));
        QTRY_VERIFY(!air->lowerMusic() && air->ducking()==0.);
        auto *talk=item("musicDip");
        QVERIFY(talk);
        const auto here=talk->mapToScene({talk->width()/2,talk->height()/2}).toPoint();
        QTest::mousePress(window,Qt::LeftButton,{},here);
        QTRY_VERIFY(air->lowerMusic());
        QTest::qWait(430);
        QTest::mouseRelease(window,Qt::LeftButton,{},here);
        QTRY_VERIFY(!air->lowerMusic());
        QTest::keyClick(window,Qt::Key_H,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(air->lowerMusic());
        QVERIFY(click("musicDip"));
        QTRY_VERIFY(!air->lowerMusic());
        QVERIFY(click("streamLock"));
        QVERIFY(click("micMute"));
        QTRY_VERIFY(mic->muted() && !inputs->feeds().mic && air->micPeak()==0);
        QVERIFY(air->locked() && desktop->open());
        // Wait for the release ramp and the next meter update.
        QTRY_VERIFY(air->ducking()==0 && air->desktopPeak()>.01);
        QVERIFY(click("desktopMute"));
        QTRY_VERIFY(inputs->feeds().desktop.isEmpty() && air->desktopPeak()==0);
        QVERIFY(click("desktopMute"));
        QVERIFY(click("micMute"));
        QTRY_VERIFY(air->micPeak()>.05 && air->desktopPeak()>.01);
        const auto saved=item("broadcastPage")->property("saved").value<QJSValue>().toVariant().toMap();
        QCOMPARE(saved["micGain"].toDouble(),mic->gain());
        QCOMPARE(saved["duckAmount"].toInt(),18);
        QVERIFY(!saved.contains("mic") && !saved.contains("desktop") && !saved.contains("lowerMusic"));
        QVERIFY(!QJsonDocument::fromVariant(saved).toJson().contains("Browser"));
        // The graph must never silently jump to a newly plugged microphone.
        voice.kill();QVERIFY(voice.waitForFinished());
        QTRY_VERIFY(!mic->enabled() && !mic->error().isEmpty());
        inputFixture(voice,1400,true);
        QTRY_COMPARE(mic->choices().size(),1);
        QVERIFY(!mic->enabled() && mic->target().isEmpty() && !inputs->feeds().mic);
        QVERIFY(desktop->open());
        QVERIFY(click("broadcastInputs"));
        QTRY_VERIFY(popup("inputMixer"));
        desktop->setEnabled(false);
        desktop->setTarget("all");desktop->setEnabled(true);
        inputFixture(second,2800,false,"Guest");
        QTRY_COMPARE(inputs->feeds().desktop.size(),2);
        // All other apps must exclude both the program and private player.
        QVERIFY(click("inputMixerAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(addToShow(3));
        QVERIFY(click("volume",.45));
        QVERIFY(click("broadcastPreviewItem0"));
        QTRY_VERIFY(playing()&&showPlaying());
        QTRY_VERIFY(item("player")->property("position").toDouble()>.2);
        QCOMPARE(inputs->feeds().desktop.size(),2);
        QVERIFY(click("broadcastInputs"));
        QTRY_VERIFY(popup("inputMixer"));
        app.kill();QVERIFY(app.waitForFinished());
        QTRY_COMPARE(inputs->feeds().desktop.size(),1);
        QVERIFY(desktop->open());
        QVERIFY(click("inputMixerAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("navStudio"));
        QTRY_VERIFY(!desktop->enabled() && !mic->enabled());
        QTRY_VERIFY(desktop->choices().isEmpty());
        QVERIFY(showPlaying()&&playing());
    }

    void broadcastVoiceOnly() {
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        QProcess voice;
        const auto cleanupInput=qScopeGuard([&]{voice.kill();voice.waitForFinished(2000);});
        inputFixture(voice,1400,true);
        tracks["tracks"]=QVariantList{};
        tracks["playlists"]=QVariantList{};
        receive("library",tracks);
        auto *air=backend->broadcast();
        auto *mic=air->inputs()->mic();
        auto *radio=air->channels().first();
        QTcpServer receiver;
        QVERIFY(receiver.listen(QHostAddress::LocalHost,0));
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(!air->loading());
        radio->configure("http://127.0.0.1:"+QString::number(receiver.serverPort())+"/voice",
                         "source","test-only",false);
        QTRY_VERIFY(radio->configured() && radio->selected());
        QVERIFY(!item("broadcastAction")->isEnabled());
        QVERIFY(click("broadcastInputs"));
        QTRY_VERIFY(popup("inputMixer"));
        QTRY_COMPARE(mic->choices().size(),1);
        mic->setTarget(mic->choices().first().toMap()["key"].toString());
        QVERIFY(click("micEnable"));
        QTRY_VERIFY(air->micPeak()>.05);
        QVERIFY(click("inputMixerAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("broadcastAction"));
        QTRY_VERIFY(popup("broadcastConfirm"));
        capture("inputs-voice-review");
        QVERIFY(click("broadcastConfirmAccept"));
        QTRY_VERIFY(receiver.hasPendingConnections());
        auto *peer=receiver.nextPendingConnection();
        QTRY_VERIFY(peer->peek(8192).contains("\r\n\r\n"));
        peer->readAll();
        peer->write("HTTP/1.1 100 Continue\r\n\r\n");
        QTRY_VERIFY(peer->bytesAvailable()>4096);
        QTRY_VERIFY(air->active() && air->micPeak()>.05 && air->left()>.05 && !playing());
        QVERIFY(!air->video());
        QCOMPARE(air->musicPeak(),0.);
        capture("inputs-voice-on-air");
        receive("updates",QVariantMap{{"managed",true},{"automatic",true},{"phase","ready"},{"latest","v0.15.0-build.12"}});
        QTRY_VERIFY(item("navUpdate"));
        QVERIFY(click("navUpdate"));
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(item("restartUpdate")&&!item("restartUpdate")->isEnabled());
        QVERIFY(item("updateRestartHint")->property("text").toString().contains("broadcast"));
        const auto sent=radio->bytes();
        QTRY_VERIFY(air->active()&&radio->bytes()>sent);
        capture("update-while-live");
        QVERIFY(click("settingsDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(air->active()&&mic->enabled());
        QVERIFY(click("broadcastAction"));
        QTRY_VERIFY(!air->active() && !mic->enabled() && !air->inputs()->feeds().mic);
        QTRY_VERIFY(air->spectrum()->levels().isEmpty());
        QVERIFY(!item("broadcastAction")->isEnabled());
    }

    void broadcastMonitorDevices() {
        const auto server=qEnvironmentVariable("GEN_TRACKS_TEST_SERVER");
        if(server.isEmpty())QSKIP("Run with tests/ci-audio");
        QCOMPARE(server,"unix:"+qEnvironmentVariable("XDG_RUNTIME_DIR")+"/pulse/native");
        QCOMPARE(server,qEnvironmentVariable("PULSE_SERVER"));
        QCOMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
        const auto pulse=[&](QStringList command) {
            QProcess process;
            command.prepend("--server="+server);
            process.start("pactl",command);
            if(!process.waitForFinished(3000) || process.exitCode()!=0)return QString("error");
            return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
        };
        const auto headphones=[&] {
            return pulse({"load-module","module-null-sink","sink_name=GT_Cue",
                          "channels=2","rate=48000","sink_properties=device.description=Headphones"});
        };
        auto module=headphones();
        QVERIFY(module.toUInt()>0);
        const auto restore=qScopeGuard([&]{
            pulse({"set-default-sink","GT_Test"});
            pulse({"set-sink-mute","GT_Test","0"});
            if(module.toUInt())pulse({"unload-module",module});
        });
        meterFixture();
        auto *pcm=backend->broadcast()->deck();
        QSignalSpy failures(pcm,&Equalizer::failure),starts(pcm,&Equalizer::started);
        QSignalSpy program(pcm,&Equalizer::programAudio);
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(backend->equalizer()->monitors().size()>=2);
        QVERIFY(addToShow());
        QVERIFY(addToShow(2));
        pcm->setOnAir(true);
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying()&&!playing());
        QTRY_VERIFY(pcm->position()>.3);
        QProcess monitor;
        // A Pulse monitor can follow the default sink even with --device.
        // Keep the probes pinned to the physical output under test.
        const auto observe=[](QProcess &probe,const QString &target) {
            probe.start("pw-record",{"--target",target,"--raw","--format","f32","--rate","48000",
                         "--channels","2","--latency","20ms","-P",
                         "{ node.dont-reconnect=true node.dont-move=true node.dont-fallback=true stream.capture.sink=true }","-"});
        };
        observe(monitor,"GT_Test");
        QVERIFY(monitor.waitForStarted());
        const auto stop=qScopeGuard([&]{monitor.terminate();monitor.waitForFinished(2000);});
        float peak=-1;
        const auto monitorPeak=[&] {
            const auto chunk=monitor.readAllStandardOutput();
            if(chunk.size()<1000)return peak;
            const auto *samples=reinterpret_cast<const float *>(chunk.constData());
            peak=0;
            for(int i=0;i<int(chunk.size()/sizeof(float));++i)peak=qMax(peak,std::abs(samples[i]));
            return peak;
        };
        QTRY_COMPARE(monitorPeak(),0.f);
        QVERIFY(click("monitorMute"));
        QTRY_VERIFY(monitorPeak()>.02f);
        QVERIFY(click("streamMute"));
        QTRY_COMPARE(backend->broadcast()->left(),0.);
        QTRY_VERIFY(monitorPeak()>.02f);
        QVERIFY(click("streamMute"));
        QVERIFY(pulse({"set-sink-mute","GT_Test","1"}).isEmpty());
        QTRY_VERIFY(backend->broadcast()->left()>.02);
        QVERIFY(pulse({"set-sink-mute","GT_Test","0"}).isEmpty());
        const auto original=pcm->position();
        QVERIFY(pulse({"set-default-sink","GT_Cue"}).isEmpty());
        QTRY_COMPARE(QMediaDevices::defaultAudioOutput().description(),"Headphones");
        QTRY_COMPARE(monitorPeak(),0.f);
        QVERIFY(click("broadcastAudioSettings"));
        QTRY_VERIFY(popup("broadcastSound"));
        QVERIFY(click("monitorOutput"));
        QTRY_VERIFY(popup("options"));
        capture("mixer-outputs");
        QVERIFY(clickOption("Headphones"));
        QTRY_VERIFY(!pcm->monitorId().isEmpty());
        const auto pin=pcm->monitorId();
        QVERIFY(pulse({"set-default-sink","GT_Test"}).isEmpty());
        QTRY_COMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
        // Pinning the current default must keep the signal on headphones
        // even when the desktop switches back to speakers.
        QTest::qWait(240);
        QTRY_COMPARE(monitorPeak(),0.f);
        QProcess cue;
        observe(cue,"GT_Cue");
        QVERIFY(cue.waitForStarted());
        QTest::qWait(450);
        cue.terminate();
        QVERIFY(cue.waitForFinished(2000));
        const auto pinned=cue.readAllStandardOutput();
        QVERIFY(pinned.size()>1000 && pinned.count(char(0))<pinned.size()/2);
        QVERIFY(pulse({"unload-module",module}).isEmpty());
        module.clear();
        QTRY_VERIFY(!pcm->monitorAvailable());
        capture("mixer-disconnected");
        QTRY_COMPARE(monitorPeak(),0.f);
        QTRY_VERIFY(pcm->position()>original+.5);
        QTRY_VERIFY(backend->broadcast()->left()>.02);
        QCOMPARE(pcm->monitorId(),pin);
        // The stream must still be sample-for-sample identical across both
        // default changes, the pin, system mute and device removal.
        QByteArray delivered;
        for(const auto &entry:program)delivered+=entry[0].toByteArray();
        QVERIFY(delivered.size()>48000*8);
        QProcess source;
        source.start("ffmpeg",{"-nostdin","-v","error","-i",temp.filePath("meter.flac"),
                     "-t",QString::number(delivered.size()/(48000*8)+1),"-ac","2","-ar","48000","-f","f32le","-"});
        QVERIFY(source.waitForFinished(5000));
        QCOMPARE(source.exitCode(),0);
        QVERIFY(source.readAllStandardOutput().startsWith(delivered));
        // Also seek and reopen the decoder while no monitor is available.
        QVERIFY(click("broadcastSoundAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("broadcastTimeline",.55));
        QTRY_VERIFY(pcm->position()>34.3);
        QTRY_VERIFY(backend->broadcast()->right()>.02);
        QVERIFY(click("broadcastTimeline",.99));
        QTRY_COMPARE_WITH_TIMEOUT(showTrack(),2,2500);
        QTRY_VERIFY(showPlaying()&&!playing());
        QTRY_VERIFY(pcm->position()>.2);
        // One initial start, two explicit seeks and the next track.
        QCOMPARE(starts.size(),4);
        module=headphones();
        QVERIFY(module.toUInt()>0);
        QTRY_VERIFY(pcm->monitorAvailable());
        QCOMPARE(pcm->monitorId(),pin);
        QCOMPARE(starts.size(),4);
        QCOMPARE(failures.size(),0);
        backend->equalizer()->setMonitorId({});
        QTRY_VERIFY(monitorPeak()>.02f);
        pcm->setOnAir(false);
        const double at=pcm->position();
        QTRY_VERIFY(pcm->position()>at+.25);
        QCOMPARE(starts.size(),4);
        QCOMPARE(failures.size(),0);
    }

    void broadcastSources() {
        auto *air=backend->broadcast();
        auto *feed=air->feed();
        QVERIFY(!air->active());
        QVERIFY(!feed->sharing());
        control(Qt::Key_9);
        page("broadcast");
        QTRY_VERIFY(feed->ready() && !air->loading());
        QCOMPARE(feed->image().size(),QSize(960,540));
        QVERIFY(!item("broadcastAction")->isEnabled());
        capture("broadcast");
        QVERIFY(addMorning());
        QVERIFY(click("noticeClose"));
        QVERIFY(!showPlaying()&&!playing());
        auto eclipse=feed->image();
        QVERIFY(click("broadcastEffectopal"));
        QTRY_VERIFY(eclipse!=feed->image());
        QVERIFY(click("broadcastSourceradio"));
        QTRY_COMPARE(feed->mode(),"radio");
        for(const auto &name:QStringList{"sleeve","pulse","dusk"}){
            auto *choice=item("broadcastSkin"+name);
            QVERIFY(choice);
            QVERIFY(QMetaObject::invokeMethod(choice,"click"));
            QTRY_COMPARE(item("broadcastPage")->property("skin").toString(),name);
            capture("radio-"+name);
        }
        QTRY_VERIFY(item("broadcastSkincassette"));
        QVERIFY(QMetaObject::invokeMethod(item("broadcastSkincassette"),"click"));
        QTRY_COMPARE(item("broadcastPage")->property("skin").toString(),"cassette");
        capture("broadcastRadio");
        QVERIFY(click("broadcastSourcecover"));
        QTRY_VERIFY(feed->ready());
        auto pic=temp.filePath("custom.png");
        QImage cover(640,400,QImage::Format_RGB32);
        cover.fill(QColor("#665599"));
        QVERIFY(cover.save(pic));
        backend->pickStationCover();
        emit picker.openSelected({QUrl::fromLocalFile(pic)});
        QTRY_COMPARE(feed->image().pixelColor(480,270),QColor("#665599"));
        QVERIFY(click("broadcastTitles"));
        QTest::qWait(235);
        int frames=0;
        auto observed=connect(feed,&ProgramFeed::programFrame,feed,[&]{++frames;});
        QTest::qWait(310);
        disconnect(observed);
        QVERIFY2(frames<3,"Stationary artwork should not be continuously redrawn");
        QVERIFY(click("broadcastTitles"));
        QCOMPARE(feed->cover(),QUrl::fromLocalFile(pic));
        feed->chooseCover(QUrl("https://example.invalid/cover.png"));
        QCOMPARE(feed->cover(),QUrl::fromLocalFile(pic));
        QVERIFY(click("broadcastSourcearea"));
        QVERIFY(!feed->ready());
        QVERIFY(!feed->sharing());
        QVERIFY(!feed->setCrop({0,0,.5,.5}));
        capture("broadcastArea");
        QVERIFY(click("broadcastSourcescreen"));
        QVERIFY(!feed->sharing());
        QVERIFY(click("broadcastSourceparty"));
        QTRY_VERIFY(feed->ready());
        QVERIFY(click("broadcastDestinations"));
        QVERIFY(click("broadcastSetupyoutube"));
        QTRY_VERIFY(popup("broadcastSetup"));
        // The private test bus has no Secret Service. Retrying must leave the
        // form usable without writing any broadcast credentials to disk.
        QVERIFY(air->keyringUnavailable());
        QVERIFY(!item("broadcastRemember")->isEnabled());
        QVERIFY(!item("broadcastRemember")->property("on").toBool());
        QCOMPARE(item("broadcastUrl")->property("text").toString(),"rtmps://a.rtmps.youtube.com:443/live2");
        item("broadcastUrl")->setProperty("text","rtmps://127.0.0.1:4443/live");
        QVERIFY(click("broadcastSecret"));
        type("onlyfortesting");
        QVERIFY(click("broadcastRetryKeyring"));
        QTRY_VERIFY(!air->loading());
        QVERIFY(air->keyringUnavailable());
        QVERIFY(item("broadcastSetupAccept")->isEnabled());
        capture("broadcastSetup");
        QVERIFY(click("broadcastSetupAccept"));
        QTRY_VERIFY(!modal());
        auto *yt=air->channels()[1];
        QTRY_VERIFY(yt->configured() && yt->selected());
        QVERIFY(!yt->remembered());
        QVERIFY(click("streamMute"));
        QVERIFY(click("broadcastAction"));
        QTRY_VERIFY(popup("broadcastConfirm"));
        QCOMPARE(item("broadcastConfirmAccept")->property("text").toString(),"Go live muted");
        capture("mixer-confirm-muted");
        QVERIFY(!air->active());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("streamMute"));
        QVERIFY(click("broadcastEnableyoutube"));
        QVERIFY(!yt->selected());
        QVERIFY(!item("broadcastAction")->isEnabled());
        yt->forget();
        QVERIFY(!yt->configured());
        if(QGuiApplication::platformName()=="offscreen"){
            window->resize(760,625);
            QTRY_VERIFY(item("broadcastJump"));
            QVERIFY(click("broadcastJump"));
            QTRY_VERIFY(item("broadcastPage")->property("atTargets").toBool());
            QVERIFY(click("broadcastJump"));
            QTRY_VERIFY(!item("broadcastPage")->property("atTargets").toBool());
        }
        QVERIFY(click("navStudio"));
        QTRY_VERIFY(!feed->ready());
        for(const auto &cmd:commands){
            auto json=QJsonDocument::fromVariant(cmd).toJson();
            QVERIFY(!json.contains("onlyfortesting"));
            QVERIFY(!json.contains("rtmps://"));
            QVERIFY(!json.contains("custom.png"));
        }
        QVERIFY(!air->active());
    }

    void broadcastNightLights() {
        meterFixture();
        auto *air=backend->broadcast();
        auto *feed=air->feed();
        window->resize(1540,1080);
        control(Qt::Key_9);
        page("broadcast");
        auto *desk=item("broadcastPage");
        QTRY_VERIFY(feed->ready() && !air->loading());
        // The initial selection must not stay bound to private listening.
        QCOMPARE(desk->property("effect").toString(),"eclipse");
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("partyStage"));
        QTest::keyClick(window,Qt::Key_9);
        QTRY_COMPARE(item("partyStage")->property("effect").toString(),"nightlights");
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("broadcastPage") && feed->ready());
        QCOMPARE(desk->property("effect").toString(),"eclipse");
        QVERIFY(click("broadcastTitles"));
        QImage previous=feed->image();
        for(const auto &id:QStringList{"lake","festival","harbor","nightlights"}){
            auto *choice=item("broadcastEffect"+id);
            QVERIFY(choice);
            QVERIFY(QMetaObject::invokeMethod(choice,"click"));
            QTRY_COMPARE(desk->property("effect").toString(),id);
            if(id!="nightlights")QTRY_VERIFY(feed->image()!=previous);
            previous=feed->image();
        }
        capture("night-lights-desk");
        QVERIFY(playing() && !showPlaying());
        QTest::qWait(180);
        const auto still=feed->image();
        QTest::qWait(230);
        QCOMPARE(feed->image(),still);
        QVERIFY(air->spectrum()->levels().isEmpty());
        QVERIFY(addMorning());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(showPlaying());
        QTRY_COMPARE(air->spectrum()->bands().size(),10);
        QTRY_VERIFY(feed->image()!=still);
        QVERIFY(playing());
        const auto lit=feed->image();
        QTRY_VERIFY(feed->image()!=lit);
        QCOMPARE(feed->image().size(),QSize(960,540));
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(!showPlaying());
        QTRY_VERIFY(air->spectrum()->bands().isEmpty());
        QTRY_COMPARE(last("draft")["value"].toMap()["broadcast"].toMap()["effect"].toString(),"nightlights");
    }

    void broadcastVideoFile() {
        if(qEnvironmentVariable("GEN_TRACKS_TEST_SERVER").isEmpty())QSKIP("Run with tests/ci-audio");
        QCOMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
        window->resize(1380,940);
        auto *air=backend->broadcast();
        auto *feed=air->feed();
        auto *movie=feed->movie();
        const auto clip=movieFixture();
        const auto portrait=movieFixture(false);
        QVERIFY(!clip.isEmpty()&&!portrait.isEmpty());
        control(Qt::Key_9);
        page("broadcast");
        QTRY_VERIFY(feed->ready());
        QVERIFY(addMorning());
        QVERIFY(click("broadcastZoomIn"));
        QVERIFY(click("broadcastSourcevideo"));
        QTRY_COMPARE(feed->mode(),"video");
        QTRY_COMPARE(item("broadcastPreview")->property("zoom").toInt(),100);
        QVERIFY(!feed->ready());
        capture("video-empty");
        QVERIFY(click("broadcastAddVideo"));
        QVERIFY(!picker.multi);
        emit picker.openSelected({QUrl::fromLocalFile(clip)});
        QTRY_VERIFY_WITH_TIMEOUT(movie->loaded()&&feed->ready(),7000);
        QVERIFY(!item("broadcastZoomIn"));
        QTRY_VERIFY(movie->hasAudio()&&movie->seekable()&&movie->playing()&&movie->position()>.12);
        QVERIFY(movie->loop()&&!movie->sound()&&!movie->fill());
        QCOMPARE(movie->name(),"Night drive.mp4");
        QCOMPARE(feed->image().size(),QSize(960,540));
        const auto still=feed->image();
        QTRY_VERIFY(still!=feed->image());
        QCOMPARE(air->videoPeak(),0.);
        QCOMPARE(item("player")->property("volume").toDouble(),0.);
        QVERIFY(click("videoSound"));
        QTRY_VERIFY(movie->sound()&&air->videoPeak()>.04);
        QVERIFY(!playing()&&air->left()>.04);
        QVERIFY(click("videoGain",.48));
        QTRY_VERIFY(movie->gain()<-13&&air->videoPeak()>0&&air->videoPeak()<.027);
        QVERIFY(click("videoMusic"));
        QTRY_VERIFY(air->musicMuted());
        QVERIFY(air->videoPeak()>0);
        capture("video-controls");
        QVERIFY(click("videoPlay"));
        QTRY_VERIFY(!movie->playing());
        QTRY_COMPARE(air->videoPeak(),0.);
        QVERIFY(click("videoTimeline",.44));
        QTRY_VERIFY(movie->position()>1.2&&movie->position()<1.6);
        QVERIFY(click("videoRestart"));
        QTRY_VERIFY(movie->playing()&&movie->position()<.6);
        movie->seek(2.9);
        QTRY_VERIFY(movie->position()>2.75);
        QTRY_VERIFY(movie->position()<1&&movie->playing());
        QVERIFY(click("videoLoop"));
        QVERIFY(!movie->loop());
        movie->seek(2.9);
        QTRY_VERIFY(!movie->playing());
        QVERIFY(feed->ready());
        QVERIFY(click("videoPlay"));
        QTRY_VERIFY(movie->playing()&&movie->position()<.75);
        QSignalSpy errors(movie,&StationVideo::failed);
        feed->chooseVideo(QUrl("https://example.invalid/private.mp4"));
        QCOMPARE(errors.size(),1);
        const auto bad=temp.filePath("bad.mp4");
        QFile file(bad);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("1234ftypisom");file.close();
        feed->chooseVideo(QUrl::fromLocalFile(bad));
        QTRY_VERIFY(errors.size()>=2);
        QCOMPARE(movie->name(),"Night drive.mp4");
        QVERIFY(feed->ready());
        QVERIFY(click("broadcastSourceparty"));
        QTRY_VERIFY(!movie->playing()&&!movie->sound());
        QVERIFY(!feed->sharing());
        QMimeData mime;mime.setUrls({QUrl::fromLocalFile(portrait)});
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        const QPointF at(456,221);
#else
        const QPoint at(456,221);
#endif
        QDragEnterEvent enter(at,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&enter);
        QVERIFY(enter.isAccepted());
        QDropEvent drop(at,Qt::CopyAction,&mime,Qt::LeftButton,Qt::NoModifier);
        QCoreApplication::sendEvent(window,&drop);
        QVERIFY(drop.isAccepted());
        QTRY_VERIFY(movie->name()=="Portrait.MP4"&&feed->mode()=="video"&&feed->ready());
        QVERIFY(!movie->hasAudio()&&!movie->sound()&&!item("videoSound")->isEnabled());
        QTRY_VERIFY(feed->image().pixelColor(480,270).blue()>150);
        QCOMPARE(feed->image().pixelColor(50,270),QColor(Qt::black));
        window->resize(1650,548);
        auto *desk = item("broadcastPage");
        QVERIFY(desk);
        QTRY_VERIFY(desk->height()<548);
        for (const auto *name : {"videoFill","videoPlay","videoTimeline","videoSound"}) {
            auto *control = item(name);
            QVERIFY(control && !control->size().isEmpty());
            QTRY_VERIFY(desk->boundingRect().contains(control->mapRectToItem(desk,control->boundingRect())));
        }
        QVERIFY(click("videoFill"));
        QTRY_VERIFY(feed->image().pixelColor(50,270).blue()>150);
        QVERIFY(feed->setOnAir(1080));
        QCOMPARE(feed->image().size(),QSize(1920,1080));
        feed->chooseVideo({});
        QVERIFY(movie->loaded());
        feed->view(false);
        QVERIFY(movie->playing());
        QVERIFY(feed->setOnAir(0));
        QVERIFY(!movie->playing());
        feed->view(true);
        QVERIFY(click("videoRemove"));
        QTRY_VERIFY(!feed->ready()&&!movie->loaded());
    }
    void broadcastCropPrivacy() {
        // Even a smoothing filter must never read a pixel outside the crop.
        QImage screen(100,100,QImage::Format_RGB32);
        screen.fill(Qt::red);
        QPainter paint(&screen);
        paint.fillRect(25,25,50,50,Qt::green);
        paint.end();
        auto pic=ProgramFeed::fitScreen(screen,{.245,.245,.51,.51},{160,90});
        QCOMPARE(pic.size(),QSize(160,90));
        QCOMPARE(pic.pixelColor(0,0),QColor(Qt::black));
        QCOMPARE(pic.pixelColor(80,45),QColor(Qt::green));
        for(int y=0;y<90;++y)
            for(int x=0;x<160;++x)QVERIFY(pic.pixelColor(x,y).red()==0);
        QVERIFY(ProgramFeed::fitScreen(screen,{0,0,1.1,.5},{160,90}).isNull());
        QVERIFY(ProgramFeed::fitScreen(screen,{},{160,90}).isNull());
    }

    void broadcastScreen() {
        if(!qEnvironmentVariableIsSet("GEN_TRACKS_TEST_CAPTURE") ||
           !qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED") ||
           QGuiApplication::primaryScreen()->name()!="HEADLESS-1")
            QSKIP("Only run on a private headless Wayland compositor with its own portal");
        auto *feed=backend->broadcast()->feed();
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(feed->ready());
        QVERIFY(click("broadcastSourcearea"));
        QVERIFY(click("broadcastShare"));
        QTRY_VERIFY_WITH_TIMEOUT(feed->hasScreen() || !feed->error().isEmpty(),8000);
        QVERIFY2(feed->hasScreen(),qPrintable(feed->error()));
        QTRY_VERIFY(popup("broadcastArea"));
        QVERIFY(!feed->ready());
        auto *area=item("areaSelection");
        QVERIFY(area);
        auto *accept=item("broadcastAreaAccept");
        QVERIFY(accept && area->mapToScene(QPointF(0,area->height())).y()<=accept->mapToScene(QPointF()).y());
        auto point=[&](double x,double y){
            return area->mapToScene(QPointF(area->width()*x,area->height()*y)).toPoint();
        };
        QTest::mousePress(window,Qt::LeftButton,{},point(.74,.69));
        QTest::mouseMove(window,point(.15,.23));
        QTest::mouseRelease(window,Qt::LeftButton,{},point(.15,.23));
        QTRY_VERIFY(item("broadcastAreaAccept")->isEnabled());
        capture("broadcastSelection");
        QVERIFY(click("broadcastAreaAccept"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(feed->ready());
        QVERIFY(!item("broadcastZoomIn"));
        QTRY_VERIFY(item("broadcastRelease"));
        auto *release = item("broadcastRelease");
        auto *desk = item("broadcastPage");
        QVERIFY(desk);
        QTRY_VERIFY(desk->boundingRect().contains(release->mapRectToItem(desk,release->boundingRect())));
        QVERIFY(qAbs(feed->crop().width()-.59)<.01);
        QVERIFY(qAbs(feed->crop().height()-.46)<.01);
        capture("broadcastCropped");
        QVERIFY(feed->setOnAir(720));
        QCOMPARE(feed->image().size(),QSize(1280,720));
        QVERIFY(!feed->setCrop({0,0,1,1}));
        feed->choose("screen");
        QCOMPARE(feed->mode(),"area");
        QSignalSpy lost(feed,&ProgramFeed::lost);
        QVERIFY(click("broadcastRelease"));
        QCOMPARE(lost.count(),1);
        QVERIFY(feed->setOnAir(0));
        QVERIFY(!feed->sharing());
        QVERIFY(!feed->ready());
        QVERIFY(click("broadcastSourcescreen"));
        QVERIFY(click("broadcastShare"));
        QTRY_VERIFY_WITH_TIMEOUT(feed->ready(),8000);
        QVERIFY(!feed->crop().isValid());
        QVERIFY(click("navStudio"));
        QTRY_VERIFY(!feed->sharing());
        QVERIFY(feed->image().isNull());
    }

    void broadcastReceivers() {
        if(!qEnvironmentVariableIsSet("GEN_TRACKS_TEST_RECEIVERS"))
            QSKIP("Run by the private receiver integration test");
        const auto ports=qEnvironmentVariable("GEN_TRACKS_TEST_RECEIVERS").split(',');
        QCOMPARE(ports.size(),5);
        for(const auto &port:ports)QVERIFY(port.toUShort()>0);
        meterFixture();
        const bool autoMix=qEnvironmentVariableIsSet("GEN_TRACKS_TEST_AUTODJ");
        const bool hosts=!autoMix && qEnvironmentVariableIsSet("GEN_TRACKS_TEST_SERVER");
        if(autoMix || hosts){
            // Distinct diagnostic carriers, exclusively on the isolated null sink.
            QVERIFY(qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED"));
            QCOMPARE(QMediaDevices::defaultAudioOutput().description(),"Isolated Gen Tracks Test");
            auto rows=tracks["tracks"].toList();
            for(int i=0;i<3;++i){
                const auto file=temp.filePath(QString("carrier%1.wav").arg(i));
                const auto tone=QString("sine=f=%1:sample_rate=48000").arg(i==2?3700:i?700:1100);
                QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi",
                    "-i",tone,"-t","62","-ac","2","-y",file}),0);
                auto t=rows[i].toMap();
                t["path"]=file;
                rows[i]=t;
            }
            tracks["tracks"]=rows;
            receive("library",tracks);
            if(hosts){
                voiceFixture();
                boardFixture();
            }
        }
        QProcess voice,app,other;
        const auto cleanupInputs=qScopeGuard([&]{
            for(auto *proc:{&voice,&app,&other})if(proc->state()!=QProcess::NotRunning) {
                proc->kill();proc->waitForFinished(2000);
            }
        });
        auto *air=backend->broadcast();
        auto *feed=air->feed();
        QVERIFY(click("navBroadcast"));
        QTRY_VERIFY(feed->ready() && !air->loading());
        const bool fullHD=qEnvironmentVariableIsSet("GEN_TRACKS_TEST_FULLHD");
        if(fullHD){
            QVERIFY(click("broadcastQuality"));
            QVERIFY(clickOption("1080p  ·  9 Mbps"));
            QTRY_VERIFY(!modal());
            QVERIFY(QMetaObject::invokeMethod(item("broadcastEffectnightlights"),"click"));
            QVERIFY(click("broadcastTitles"));
        }
        QVERIFY(addMorning());
        QCOMPARE(showOrder(),QVariantList({2,1}));
        QVERIFY(!showPlaying()&&!playing());
        auto *desk=item("broadcastPage");
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(desk->property("loop").toBool());
        item("player")->setProperty("repeatMode",2);
        if(autoMix){
            QVERIFY(click("broadcastAutoDj"));
            QTRY_VERIFY(popup("autoDjDialog"));
            QVERIFY(click("autoDjProfilehiphop"));
            QVERIFY(click("autoDjFadeMinus"));
            QVERIFY(click("autoDjFadeMinus"));
            QVERIFY(click("autoDjDialogAccept"));
            QTRY_VERIFY_WITH_TIMEOUT(showPlaying(),4000);
            QTRY_COMPARE_WITH_TIMEOUT(air->deck()->dj().value("next").toInt(),2,5000);
            QVERIFY(click("autoDjDialogAccept"));
            QTRY_VERIFY(!modal());
        }
        const auto channels=air->channels();
        for(int i=0;i<channels.size();++i) {
            auto *ch=channels[i];
            const auto url=(i?"rtmp://127.0.0.1:":"http://127.0.0.1:")+ports[i]+(i?"/live":"/test.mp3");
            ch->configure(url,i?"":"source","test-broadcast-token",false);
            QTRY_VERIFY(!ch->busy());
            QVERIFY2(ch->selected()&&ch->configured(),qPrintable(ch->error()));
        }
        if(hosts)QVERIFY(click("dropMonitor"));
        QVERIFY(click("broadcastAction"));
        QTRY_VERIFY(popup("broadcastConfirm"));
        capture("broadcastConfirm");
        QVERIFY(click("broadcastConfirmAccept"));
        QTRY_VERIFY(air->active());
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(showPlaying());
        QCOMPARE(showTrack(),2);
        QVERIFY(!playing());
        if(hosts){
            // The private pad mode must survive the change to a live show.
            QVERIFY(item("dropMonitor")->property("active").toBool());
            QVERIFY(click("dropMonitor"));
        }
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(!desk->property("loop").toBool());
        QVERIFY(click("broadcastRepeat"));
        QVERIFY(desk->property("loop").toBool());
        QCOMPARE(item("player")->property("repeatMode").toInt(),2);
        QTRY_VERIFY_WITH_TIMEOUT(air->liveCount()==3 || !air->active(),7000);
        for(auto *c:channels)QVERIFY2(c->state()=="live",qPrintable(c->service()+": "+c->error()));
        QCOMPARE(feed->image().size(),fullHD?QSize(1920,1080):QSize(1280,720));
        if(fullHD){
            QCOMPARE(desk->property("effect").toString(),"nightlights");
            const auto firstFrame=feed->image();
            QTRY_VERIFY(feed->image()!=firstFrame);
        }
        QTest::qWait(650);
        capture("broadcastLive");
        QVERIFY(air->locked());
        QVERIFY(!item("streamGain")->isEnabled());
        if(qEnvironmentVariableIsSet("GEN_TRACKS_TEST_SERVER")){
            // A vanished pinned output must not couple the encoder to the
            // next local device. Exercise the real start/stop wiring too.
            auto *pcm=backend->equalizer();
            auto at=air->deck()->position();
            pcm->setMonitorId("missing-test-device");
            QVERIFY(!pcm->monitorAvailable());
            QTRY_VERIFY(air->deck()->position()>at+.3);
            QTRY_VERIFY(air->left()>.02);
            QCOMPARE(air->liveCount(),3);
            if(!autoMix)pcm->setMonitorId({});
        }
        if(!autoMix && qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED")) {
            // The receiver checks the actual decoded MP3 and both AAC feeds
            // for these three stages. Keep playing on a muted monitor first.
            QTRY_VERIFY(air->left()>.04 && air->right()>.04);
            QVERIFY(click("streamLock"));
            air->setStreamGain(-18.);
            QTest::qWait(950);
            QVERIFY(air->left()>0 && air->left()<.13);
            QVERIFY(click("monitorMute"));
            QVERIFY(desk->property("monitorLevel").toDouble()>0);
            QVERIFY(click("streamMute"));
            QTRY_VERIFY(air->left()==0 && air->right()==0);
            QVERIFY(item("broadcastAudioWarning"));
            const double at=air->deck()->position();
            capture("broadcastMuted");
            QTest::qWait(850);
            QVERIFY(air->deck()->position()>at+.6);
            QCOMPARE(air->liveCount(),3);
            QVERIFY(!air->silent());
            QVERIFY(click("streamMute"));
            QVERIFY(!item("broadcastAudioWarning"));
            air->setStreamGain(0.);
            QVERIFY(click("streamLock"));
            QTRY_VERIFY(air->left()>.04 && air->right()>.04);
            QVERIFY(click("monitorMute"));
            QCOMPARE(desk->property("monitorLevel").toDouble(),0.);
            QTest::qWait(600);
        }
        if(hosts) {
            inputFixture(voice,1400,true);
            inputFixture(app,2100);
            inputFixture(other,2800,false,"Private");
            auto *mic=air->inputs()->mic();
            auto *desktop=air->inputs()->desktop();
            QVERIFY(click("broadcastInputs"));
            QTRY_VERIFY(popup("inputMixer"));
            QTRY_COMPARE(mic->choices().size(),1);
            QTRY_COMPARE(desktop->choices().size(),3);
            QVERIFY(click("desktopSource"));
            QTRY_VERIFY(popup("options"));
            QVERIFY(clickOption("Browser"));
            QTRY_VERIFY(!desktop->target().isEmpty());
            QVERIFY(click("desktopEnable"));
            QTRY_VERIFY(popup("confirm"));
            QVERIFY(!desktop->enabled());
            QVERIFY(click("confirmAccept"));
            // Audio can arrive while the confirmation still intercepts clicks.
            // Wait for its close transition before using the mixer underneath.
            QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
            QTRY_VERIFY(air->desktopPeak()>.05);
            QVERIFY(click("micSource"));
            QTRY_VERIFY(popup("options"));
            QVERIFY(clickOption("Studio microphone"));
            QTRY_VERIFY(!mic->target().isEmpty());
            QVERIFY(click("micEnable"));
            QTRY_VERIFY(popup("confirm"));
            QVERIFY(!mic->enabled() && !air->inputs()->feeds().mic);
            QVERIFY(click("confirmAccept"));
            QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
            QTRY_VERIFY(air->micPeak()>.05 && air->ducking()>11);
            QVERIFY(click("inputMixerAccept"));
            QTRY_VERIFY(!modal());
            QVERIFY(air->locked());
            capture("broadcastHost");
            QTest::qWait(950);
            // A real, audible preview has a unique frequency. Every encoded
            // output is decoded and checked for that frequency by Python.
            const double liveAt=air->deck()->position();
            QVERIFY(click("broadcastQueueAdd"));
            QTRY_VERIFY(popup("broadcastQueuePicker"));
            QVERIFY(click("broadcastCueToggle"));
            QVERIFY(click("broadcastListen3"));
            QTRY_VERIFY(playing()&&item("player")->property("position").toDouble()>.2);
            QCOMPARE(item("player")->property("idNow").toInt(),3);
            QCOMPARE(desk->property("programTitle").toString(),"High tide");
            QVERIFY(click("broadcastAppend3"));
            QTRY_VERIFY(!modal());
            QCOMPARE(showOrder(),QVariantList({2,1,3}));
            QTRY_VERIFY(showPlaying()&&air->deck()->position()>liveAt+.5);
            capture("broadcastPrivate");
            // A recorded drop shares the same ducking envelope as the mic.
            // The local output is still muted. Only the sender gets the clip.
            QTest::keyClick(window,Qt::Key_1,Qt::AltModifier);
            QTRY_VERIFY(air->voiceId()==7 && air->voicePeak()>.05 && air->micPeak()>.05);
            QCOMPARE(air->ducking(),12.);
            QTest::qWait(770);
            QTest::keyClick(window,Qt::Key_X,Qt::ControlModifier|Qt::ShiftModifier);
            QTRY_VERIFY(!air->voiceId() && air->voicePeak()==0.);
            // Pause only the player. The live talk and desktop continue.
            QVERIFY(click("broadcastPlay"));
            QTRY_VERIFY(!showPlaying() && air->musicPeak()==0. && playing());
            QTest::qWait(600);
            QVERIFY(air->micPeak()>.05 && air->desktopPeak()>.05);
            QVERIFY(click("broadcastPlay"));
            QTRY_VERIFY(showPlaying() && air->musicPeak()>.01 && playing());
            QTest::keyClick(window,Qt::Key_B,Qt::ControlModifier|Qt::ShiftModifier);
            QTRY_VERIFY(mic->muted() && air->ducking()==0 && air->musicPeak()>.05);
            QTest::qWait(620);
            QVERIFY(click("desktopMute"));
            QTRY_VERIFY(air->desktopPeak()==0);
            QVERIFY(click("musicDip"));
            QTRY_VERIFY(air->lowerMusic() && air->ducking()>11);
            QTest::qWait(650);
            QVERIFY(click("musicDip"));
            QTRY_COMPARE(air->ducking(),0.);
            QTest::qWait(480);
            // Audition a different carrier. No receiver may hear this one.
            const auto preview=temp.filePath("private-voice.wav");
            QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi",
                "-i","sine=f=3100:sample_rate=48000","-t","1","-ac","2",preview}),0);
            QVERIFY(click("monitorMute"));
            QVERIFY(playing());
            QVERIFY(air->playVoice(-82,preview,true));
            QTRY_VERIFY(air->privateVoice()&&air->voicePosition()>.2);
            QTRY_COMPARE(air->voiceId(),0);
            QCOMPARE(air->voicePeak(),0.);
            QCOMPARE(air->ducking(),0.);
            QVERIFY(click("monitorMute"));
            QVERIFY(click("voiceDrops"));
            QTRY_VERIFY(!item("voicePad0"));
            QCOMPARE(air->liveCount(),3);
        }
        if(autoMix){
            QTRY_VERIFY(item("broadcastMixNow")->isEnabled());
            QVERIFY(click("broadcastMixNow"));
            QTRY_VERIFY(air->deck()->dj().value("fading").toBool());
            backend->equalizer()->setMonitorId({});
            QTRY_COMPARE_WITH_TIMEOUT(showTrack(),1,4000);
            QCOMPARE(air->liveCount(),3);
        }
        QVERIFY(!window->close());
        QTRY_VERIFY(popup("confirm"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QCOMPARE(air->liveCount(),3);
        QVERIFY(click("navStudio"));
        if(hosts) {
            QVERIFY(click("playerMic"));
            QTRY_VERIFY(air->micPeak()>.05);
            QVERIFY(click("playerMic"));
            QTRY_VERIFY(air->micPeak()==0.);
        }
        auto before=feed->image();
        QTest::qWait(670);
        QVERIFY(feed->onAir());
        QVERIFY(feed->ready());
        if(qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED")){
            QVERIFY(before!=feed->image());
            QVERIFY(air->left()>0 && air->right()>0);
        }
        QVERIFY(click("navBroadcast"));
        QVERIFY(click("broadcastSourceradio"));
        QTest::qWait(670);
        for(auto *c:channels)QVERIFY(c->bytes()>16000);
        if(hosts){
            // Switch to the new picture while live. Picking a video and
            // enabling its soundtrack both need deliberate, separate actions.
            auto *movie=feed->movie();
            const auto file=movieFixture();
            QVERIFY(!file.isEmpty());
            QVERIFY(click("broadcastSourcevideo"));
            emit picker.openSelected({QUrl::fromLocalFile(file)});
            QTRY_VERIFY(popup("confirm"));
            QCOMPARE(feed->mode(),"radio");
            QVERIFY(!movie->loaded()&&!movie->loading());
            QVERIFY(click("confirmAccept"));
            QTRY_VERIFY(!modal());
            QTRY_VERIFY(movie->loaded()&&movie->playing()&&feed->mode()=="video");
            QTRY_VERIFY(movie->position()>.6);
            QCOMPARE(air->videoPeak(),0.);
            QVERIFY(!movie->sound());
            QVERIFY(click("videoSound"));
            QTRY_VERIFY(popup("confirm"));
            QVERIFY(!movie->sound());
            QVERIFY(click("confirmAccept"));
            QTRY_VERIFY(!modal()&&movie->sound()&&air->videoPeak()>.04);
            QCOMPARE(desk->property("monitorLevel").toDouble(),0.);
            QCOMPARE(air->liveCount(),3);
            QTest::qWait(940);
            QVERIFY(click("videoSound"));
            QTRY_COMPARE(air->videoPeak(),0.);
            QTest::qWait(360);
            QVERIFY(!movie->sound()&&air->musicPeak()>.05);
        }
        QImage card(400,240,QImage::Format_RGB32);
        card.fill(QColor("#376492"));
        const auto file=temp.filePath("on-air.png");
        QVERIFY(card.save(file));
        feed->chooseCover(QUrl::fromLocalFile(file));
        QVERIFY(click("broadcastSourcecover"));
        if(desk->property("titles").toBool())QVERIFY(click("broadcastTitles"));
        QTRY_COMPARE(feed->image().pixelColor(feed->image().rect().center()),QColor("#376492"));
        if(hosts){
            // Keep the expanded pads on screen when returning to audio only.
            QVERIFY(click("voiceDrops"));
            QTRY_VERIFY(item("voicePad5"));
        }
        QTest::qWait(825);
        QVERIFY(click("broadcastDestinations"));
        QVERIFY(click("broadcastStopx"));
        QCOMPARE(air->liveCount(),2);
        QVERIFY(air->video());
        auto sent=channels[1]->bytes();
        QTRY_VERIFY(channels[1]->bytes()>sent);
        QVERIFY(click("broadcastStopyoutube"));
        QCOMPARE(air->liveCount(),1);
        QVERIFY(!air->video());
        QVERIFY(!feed->onAir());
        QTRY_VERIFY(item("broadcastAudioOnly"));
        QVERIFY(feed->image().isNull());
        capture("broadcastIcecast");
        if(hosts){
            QTRY_VERIFY(item("voicePad5") && item("voicePad5")->width()>0);
            QVERIFY(click("dropMonitor"));
            QTRY_VERIFY(item("dropMonitor") && item("dropMonitor")->property("active").toBool());
            QVERIFY(click("dropMonitor"));
            QVERIFY(click("voiceDrops"));
            QTRY_VERIFY(!item("voicePad0"));
        }
        sent=channels[0]->bytes();
        QTRY_VERIFY(channels[0]->bytes()>sent);
        QVERIFY(click("broadcastAction"));
        QTRY_VERIFY(!air->active());
        QVERIFY(!air->locked());
        QVERIFY(!air->inputs()->mic()->enabled() && !air->inputs()->desktop()->enabled());
        QVERIFY(!showPlaying());
        QCOMPARE(playing(),hosts);
        if(autoMix){
            QVERIFY(click("broadcastDestinations"));
            QVERIFY(click("broadcastAutoDj"));
            QTRY_VERIFY(popup("autoDjDialog"));
            QVERIFY(click("autoDjDialogExtra"));
            QTest::keyClick(window,Qt::Key_Escape);
            QTRY_VERIFY(!modal());
            QVERIFY(!showPlaying());
            QVERIFY(click("broadcastDestinations"));
        }
        QCOMPARE(item("player")->property("repeatMode").toInt(),2);
        QTest::qWait(250);

        // Start each video service by itself. The second gets a standalone
        // looping MP4 with a synchronous flash and audio pulse. Reopening
        // the encoder must also preserve each service's own GOP.
        QVERIFY(click("broadcastEnableicecast"));
        QVERIFY(!channels[0]->selected());
        for(int i=1;i<=2;++i){
            auto *dest=channels[i];
            const auto url="rtmp://127.0.0.1:"+ports[i+2]+"/live";
            dest->configure(url,"","test-broadcast-token",false);
            QTRY_VERIFY(!dest->busy() && dest->selected());
            if(hosts&&i==2){
                // Rehearse before selecting a standalone video. Starting
                // it should pause the queue even if a voice slot is next.
                QVERIFY(click("broadcastDestinations"));
                QVERIFY(click("broadcastPlay"));
                QTRY_VERIFY(showPlaying());
                QVERIFY(click("broadcastDestinations"));
                const auto file=temp.filePath("Timing.mp4");
                QCOMPARE(QProcess::execute("ffmpeg",{"-nostdin","-v","error",
                    "-f","lavfi","-i","color=c=0x376492:r=25:s=640x360:d=2,"
                        "drawbox=200:100:240:160:white:t=fill:enable='between(mod(n,25),10,14)'",
                    "-f","lavfi","-i","aevalsrc='0.15*sin(2*PI*997*t)*between(mod(t,1),0.4,0.6)':s=44100:d=2",
                    "-c:v","libx264","-preset","ultrafast","-pix_fmt","yuv420p","-c:a","aac",file}),0);
                auto *movie=feed->movie();
                feed->chooseVideo(QUrl::fromLocalFile(file));
                QTRY_VERIFY(movie->name()=="Timing.mp4"&&movie->playing()&&movie->hasAudio());
                QVERIFY(!movie->sound());
                QVERIFY(click("videoSound"));
                QVERIFY(click("videoMusic"));
                QTRY_VERIFY(movie->sound()&&movie->loop()&&air->musicMuted());
                movie->seek(1.25);
                QTRY_VERIFY(movie->position()>1.);
            }
            QTRY_VERIFY(feed->ready());
            QVERIFY(click("broadcastAction"));
            QTRY_VERIFY(popup("broadcastConfirm"));
            QVERIFY(click("broadcastConfirmAccept"));
            QTRY_VERIFY_WITH_TIMEOUT(air->liveCount()==1,7000);
            QCOMPARE(dest->state(),"live");
            QCOMPARE(channels[0]->state(),"idle");
            QCOMPARE(channels[3-i]->state(),"idle");
            QTest::qWait(i==1?2750:3750);
            QVERIFY(dest->bytes()>16000);
            if(hosts&&i==2){
                QVERIFY(feed->movie()->playing()&&feed->movie()->sound());
                QVERIFY(!showPlaying());
                QCOMPARE(air->musicPeak(),0.);
                QCOMPARE(air->voicePeak(),0.);
            }
            QVERIFY(click("broadcastStop"+dest->service()));
            QTRY_VERIFY(!air->active());
            QVERIFY(!dest->selected());
            QVERIFY(!showPlaying());
            QCOMPARE(playing(),hosts);
        }
        QTest::qWait(250);
    }

    void broadcastRecovery() {
        if(!qEnvironmentVariableIsSet("GEN_TRACKS_TEST_RECEIVERS"))
            QSKIP("Run by the private receiver integration test");
        auto *air=backend->broadcast();
        auto *radio=air->channels().front();
        QTcpServer receiver;
        QVERIFY(receiver.listen(QHostAddress::LocalHost,0));
        radio->configure("http://127.0.0.1:"+QString::number(receiver.serverPort())+"/private",
                         "source","test-only",false);
        QTRY_VERIFY(radio->configured());
        int attempts=0;
        connect(&receiver,&QTcpServer::newConnection,&receiver,[&]{
            auto *peer=receiver.nextPendingConnection();
            const int run=++attempts;
            connect(peer,&QTcpSocket::readyRead,peer,[peer,run]{
                if(!peer->property("headers").toBool()){
                    if(!peer->peek(8192).contains("\r\n\r\n"))return;
                    peer->readAll();
                    peer->setProperty("headers",true);
                    if(run==3){
                        peer->write("HTTP/1.1 401 Unauthorized\r\nContent-Length: 0\r\n\r\n");
                        peer->disconnectFromHost();
                    }else peer->write("HTTP/1.1 100 Continue\r\n\r\n");
                }else{
                    peer->readAll();
                    if(run==1)peer->abort();
                }
            });
        });
        QVERIFY(air->start(0,0,"Radio"));
        QVERIFY(!air->video());
        QVERIFY(!air->feed()->ready());
        QTRY_COMPARE(radio->state(),"reconnecting");
        QTRY_COMPARE_WITH_TIMEOUT(radio->state(),"live",5000);
        QCOMPARE(attempts,2);
        QVERIFY(!radio->error().contains("test-only"));
        QTRY_VERIFY_WITH_TIMEOUT(air->silent(),6000);
        QCOMPARE(item("navBroadcast")->property("badge").toString(),"Silent");
        air->setLocked(false);
        air->setStreamMuted(true);
        QVERIFY(!air->silent());
        QCOMPARE(item("navBroadcast")->property("badge").toString(),"Muted");
        air->setStreamMuted(false);
        air->stop();
        QVERIFY(!air->active());
        QVERIFY(air->start(0,0,"Radio"));
        QTRY_VERIFY(!air->active());
        QCOMPARE(radio->state(),"failed");
        QCOMPARE(attempts,3);
        QCOMPARE(radio->retries(),0);
        QVERIFY(!radio->error().isEmpty());
        QVERIFY(!radio->error().contains("test-only"));
    }

    void autoDjExplainsWhyOneSongCannotStart(){
        auto playlist=tracks["playlists"].toList()[0].toMap();
        playlist["members"]=QVariantList{1};
        tracks["playlists"]=QVariantList{playlist};
        receive("library",tracks);
        QVERIFY(click("playlist0"));
        page("playlist");
        QVERIFY(click("playlistAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QTRY_VERIFY(item("autoDjNeedsSongs"));
        QVERIFY(!item("autoDjDialogAccept")->isEnabled());
        QVERIFY(item("autoDjPrep")->isEnabled());
        capture("autoDjSingle");
        QVERIFY(click("autoDjSource"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Current queue"));
        QTRY_VERIFY(!item("autoDjNeedsSongs"));
        QTRY_VERIFY(item("autoDjDialogAccept")->isEnabled());
    }
    void autoDjProfiles(){
        QVERIFY(click("playlist0"));
        page("playlist");
        capture("autoDjPlaylist");
        QVERIFY(click("playlistAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QCOMPARE(item("autoDjSource")->property("value").toInt(),7);
        QCOMPARE(item("autoDjCurrentTitle")->property("text").toString(),"High tide");
        QCOMPARE(item("autoDjNextTitle")->property("text").toString(),"Night lights");
        for(const auto &id:{"balanced","edm","festival","lounge","house","pop","hiphop","ambient"}){
            const QString name="autoDjProfile"+QString::fromLatin1(id);
            QVERIFY(click(name));
            QVERIFY(item(name)->property("selected").toBool());
        }
        QCOMPARE(item("autoDjTempo")->property("value").toInt(),0);
        QVERIFY(click("autoDjProfilefestival"));
        QCOMPARE(item("autoDjFade")->property("value").toInt(),8);
        QCOMPARE(item("autoDjTempo")->property("value").toInt(),7);
        QVERIFY(item("autoDjSmart")->property("on").toBool());
        QVERIFY(click("autoDjFadePlus"));
        QVERIFY(click("autoDjStems"));
        QVERIFY(click("autoDjProfilehouse"));
        QCOMPARE(item("autoDjFade")->property("value").toInt(),24);
        QVERIFY(item("autoDjStems")->property("on").toBool());
        QVERIFY(click("autoDjProfilefestival"));
        QCOMPARE(item("autoDjFade")->property("value").toInt(),9);
        QVERIFY(!item("autoDjStems")->property("on").toBool());
        QVERIFY(click("autoDjReset"));
        QCOMPARE(item("autoDjFade")->property("value").toInt(),8);
        QVERIFY(item("autoDjStems")->property("on").toBool());
        QTest::mouseMove(window,QPoint(8,8));
        capture("autoDjProfiles");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(!playing());
        QVERIFY(!backend->equalizer()->isOpen());
        QVERIFY(QMetaObject::invokeMethod(window,"saveDraft"));
        const auto prefs=last("draft").value("value").toMap().value("autoDj").toMap();
        QCOMPARE(prefs.value("mode").toString(),"festival");
        QVERIFY(!prefs.contains("active"));
        QVERIFY(click("navBroadcast"));
        QVERIFY(addMorning());
        QVERIFY(click("broadcastAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(item("autoDjProfilebalanced")->property("selected").toBool());
        QVERIFY(!item("autoDjSource")&&!item("autoDjPrep"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("navStudio"));
        QTest::keyClick(window,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(item("autoDjProfilefestival")->property("selected").toBool());
        QVERIFY(click("autoDjPrep"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Separate stems"));
        QTRY_VERIFY(popup("stemsDialog"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTest::keyClick(window,Qt::Key_D,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(click("autoDjSource"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Morning"));
        QTRY_COMPARE(item("autoDjSource")->property("value").toInt(),7);
        QVERIFY(!backend->broadcast()->active());
    }

    void autoDjPlayback(){
        auto *pcm=backend->equalizer();
        if(!pcm->supported())QSKIP("No stereo 48 kHz output available");
        const bool isolated=qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED") &&
            QMediaDevices::defaultAudioOutput().description()=="Isolated Gen Tracks Test";
        meterFixture();
        // Only linked saved parts may enter the two decks. Distinct tracks
        // in the library stand in for a four-way and a two-way separation.
        auto songs=tracks["tracks"].toList();
        for(int i=3;i<6;++i){
            auto part=songs[i].toMap();
            part["source"]="stem";
            part["path"]=sample;
            part["stem"]=i==4?"bass":"vocals";
            part["recipe"]=QVariantMap{{"parent",i==5?3:2}};
            part["stem_gain"]=.95;
            songs[i]=part;
        }
        tracks["tracks"]=songs;
        receive("library",tracks);
        auto *player=item("player");
        QVERIFY(player);
        QVERIFY(click("playlist0"));
        page("playlist");
        QVERIFY(click("playlistAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(click("autoDjProfilefestival"));
        if(!isolated)QVERIFY(click("autoDjTrim")); // Default fixtures are digital silence.
        QVERIFY(click("autoDjFadeMinus"));
        QSignalSpy tap(pcm,&Equalizer::programAudio);
        QSignalSpy handoffs(pcm,&Equalizer::handoff);
        QVERIFY(click("autoDjDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(playing(),4000);
        QCOMPARE(player->property("sourcePlaylist").toInt(),7);
        QCOMPARE(player->property("idNow").toInt(),2);
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("next").toInt(),1,5000);
        QCOMPARE(pcm->dj().value("layers").toInt(),2);
        QCOMPARE(item("autoDjCurrentLayers")->property("text").toString(),"Vocals + bass");
        QCOMPARE(item("autoDjNextLayers")->property("text").toString(),"Original");
        QVERIFY(!tap.isEmpty());
        QCOMPARE(handoffs.count(),1);
        QCOMPARE(last("played").value("id").toInt(),2);
        const auto firstPlay=last("played");
        const auto firstCount=commands.count(firstPlay);
        QVERIFY(click("autoDjPause"));
        QTRY_VERIFY(!playing());
        QVERIFY(!pcm->isOpen());
        QVERIFY(click("autoDjPause"));
        QTRY_VERIFY_WITH_TIMEOUT(playing(),4000);
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("next").toInt(),1,5000);
        QCOMPARE(handoffs.count(),2);
        QCOMPARE(commands.count(firstPlay),firstCount);
        // Replace the cued member while the first track is still playing.
        auto lists=tracks["playlists"].toList();
        auto list=lists[0].toMap();
        list["members"]=QVariantList{2,3};
        lists[0]=list;
        tracks["playlists"]=lists;
        receive("library",tracks);
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("next").toInt(),3,5000);
        QCOMPARE(pcm->dj().value("nextLayers").toInt(),1);
        QCOMPARE(item("autoDjNextLayers")->property("text").toString(),"Vocals");
        QCOMPARE(player->property("idNow").toInt(),2);
        QVERIFY(click("autoDjProfilehiphop"));
        if(!isolated)QVERIFY(click("autoDjTrim"));
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("span").toInt(),4,5000);
        QVERIFY(click("autoDjMixNow"));
        QTRY_VERIFY_WITH_TIMEOUT(pcm->dj().value("fading").toBool(),3000);
        QTest::mouseMove(window,QPoint(8,8));
        QTest::qWait(720);
        capture("autoDjLive");
        QCOMPARE(player->property("idNow").toInt(),2);
        QVERIFY(playing());
        QVERIFY(click("autoDjPause"));
        QTRY_VERIFY(!playing());
        QVERIFY(pcm->dj().value("fading").toBool());
        const auto frozen=player->property("position").toDouble();
        QTest::qWait(250);
        QCOMPARE(player->property("position").toDouble(),frozen);
        QVERIFY(click("autoDjPause"));
        QTRY_VERIFY(playing());
        QVERIFY(pcm->dj().value("fading").toBool());
        QTRY_COMPARE_WITH_TIMEOUT(player->property("idNow").toInt(),3,5500);
        QCOMPARE(handoffs.count(),3);
        QCOMPARE(commands.count(firstPlay),firstCount);
        QCOMPARE(last("played").value("id").toInt(),3);
        QVERIFY(player->property("position").toDouble()>=3.9);
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("next").toInt(),2,4000);
        QCOMPARE(item("autoDjCurrentTitle")->property("text").toString(),"Dawn");
        QCOMPARE(item("autoDjNextTitle")->property("text").toString(),"High tide");
        QVERIFY(click("autoDjDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(click("timeline",.55));
        QTRY_VERIFY_WITH_TIMEOUT(pcm->position()>33,3000);
        QVERIFY(click("navBroadcast"));
        // A local mix does not populate the broadcast queue. Run a second
        // independent mix with its own profile, then pause only that mix.
        QVERIFY(!item("broadcastMixNow")&&!showPlaying()&&showOrder().isEmpty());
        QVERIFY(addMorning());
        QVERIFY(click("broadcastAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(item("autoDjProfilebalanced")->property("selected").toBool());
        if(!isolated)QVERIFY(click("autoDjTrim"));
        QVERIFY(click("autoDjDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(showPlaying()&&playing(),4000);
        QTRY_VERIFY_WITH_TIMEOUT(backend->broadcast()->deck()->dj().value("next").toInt(),5000);
        QCOMPARE(showTrack(),2);
        QCOMPARE(player->property("idNow").toInt(),3);
        QCOMPARE(backend->broadcast()->deck()->dj().value("layers").toInt(),2);
        QVERIFY(click("autoDjDialogAccept"));
        QTRY_VERIFY(!modal());
        QTRY_VERIFY(item("broadcastMixNow")&&item("broadcastMixNow")->isEnabled());
        capture("autoDjBroadcast");
        QVERIFY(click("broadcastMixNow"));
        QTRY_VERIFY(backend->broadcast()->deck()->dj().value("fading").toBool());
        QVERIFY(click("broadcastPlay"));
        QTRY_VERIFY(!showPlaying()&&playing());
        QVERIFY(!pcm->dj().value("fading").toBool());
        QVERIFY(click("navStudio"));
        QVERIFY(click("playerAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        const int starts=commands.count(last("played"));
        QVERIFY(click("autoDjDialogExtra"));
        QTRY_VERIFY(pcm->dj().isEmpty());
        QTRY_VERIFY(playing());
        QCOMPARE(commands.count(last("played")),starts);
        QCOMPARE(player->property("idNow").toInt(),3);
        QCOMPARE(player->property("repeatMode").toInt(),0);
        QCOMPARE(showTrack(),2);
        QVERIFY(!showPlaying()&&backend->broadcast()->deck()->dj().value("fading").toBool());
        QVERIFY(!backend->broadcast()->active());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("play"));
        QTRY_VERIFY(!playing());
    }

    void autoDjUnavailable(){
        auto *pcm=backend->equalizer();
        if(!pcm->supported())QSKIP("No stereo 48 kHz output available");
        auto songs=tracks["tracks"].toList();
        auto lost=songs[1].toMap();
        lost["path"]=temp.filePath("absent.flac");
        songs[1]=lost;
        tracks["tracks"]=songs;
        receive("library",tracks);
        QVERIFY(click("playlist0"));
        page("playlist");
        QVERIFY(click("playlistAutoDj"));
        QTRY_VERIFY(popup("autoDjDialog"));
        QVERIFY(click("autoDjTrim"));
        QVERIFY(click("autoDjDialogAccept"));
        QTRY_VERIFY_WITH_TIMEOUT(playing(),4000);
        QTRY_COMPARE_WITH_TIMEOUT(pcm->dj().value("next").toInt(),1,5000);
        QCOMPARE(pcm->dj().value("skipped").toInt(),1);
        QCOMPARE(last("played").value("id").toInt(),1);
        QCOMPARE(item("player")->property("idNow").toInt(),1);
        for (const auto &command:commands)
            if(command.value("op")=="played")QCOMPARE(command.value("id").toInt(),1);
        QVERIFY(click("autoDjRepeat"));
        QTRY_VERIFY(!pcm->dj().value("waiting").toBool()&&!pcm->dj().value("next").toInt());
        QVERIFY(click("autoDjPause"));
        QVERIFY(click("autoDjDialogExtra"));
        QTRY_VERIFY(!pcm->isOpen());
    }

    void streamWithEqualizer() {
        const auto device=QMediaDevices::defaultAudioOutput();
        const bool isolated=qEnvironmentVariableIsSet("GEN_TRACKS_TEST_ISOLATED") &&
            device.description()=="Isolated Gen Tracks Test";
        // Silence on a desktop. A private dummy output can also exercise the
        // meters and let the output test measure the actual post-filter PCM.
        if (isolated) {
            const auto tone=temp.filePath("probe.wav");
            QCOMPARE(QProcess::execute("ffmpeg", {"-nostdin","-loglevel","error","-f","lavfi",
                "-i","sine=f=125:sample_rate=44100","-ac","2","-t","62","-y",tone}),0);
            auto songs=tracks.value("tracks").toList();
            auto first=songs[0].toMap();
            first["path"]=tone;
            songs[0]=first;
            tracks["tracks"]=songs;
            receive("library",tracks);
            item("player")->setProperty("volume",.75);
        }
        auto *p=item("player");
        QVERIFY(click("play"));
        QTRY_VERIFY(playing());
        QTRY_VERIFY(p->property("position").toDouble()>.4);
        QVERIFY(click("playerEq"));
        QTRY_VERIFY(popup("equalizerDialog"));
        const int starts=commands.count(last("played"));
        QVERIFY(click("eqNext"));
        if (!backend->equalizer()->supported()) {
            QTRY_VERIFY(popup("error"));
            return;
        }
        QTRY_VERIFY_WITH_TIMEOUT(backend->equalizer()->position()>1.4,3000);
        QVERIFY(playing());
        QCOMPARE(commands.count(last("played")),starts);
        QTest::mouseMove(window,QPoint(12,12));
        if (isolated) {
            const auto values=backend->spectrum()->bands();
            QCOMPARE(values.size(),10);
            QVERIFY(values[2].toDouble()>.5);
        }
        capture("eqLive");
        QVERIFY(click("eqSwitch"));
        QTRY_VERIFY_WITH_TIMEOUT(backend->equalizer()->position()>2.45,2500);
        QVERIFY(click("eqPlay"));
        QTRY_VERIFY(!playing());
        const double at=p->property("position").toDouble();
        QTest::qWait(140);
        QCOMPARE(p->property("position").toDouble(),at);
        QVERIFY(click("eqSwitch"));
        QVERIFY(click("eqPlay"));
        QTRY_VERIFY_WITH_TIMEOUT(p->property("position").toDouble()>at+.15,1300);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(click("timeline",.55));
        QTRY_VERIFY_WITH_TIMEOUT(playing(),1000);
        QTRY_VERIFY_WITH_TIMEOUT(backend->equalizer()->position()>34.3,1500);
        QVERIFY(click("timeline",.99));
        QTRY_COMPARE_WITH_TIMEOUT(p->property("idNow").toInt(),2,2000);
        QTRY_VERIFY(playing());
        QVERIFY(click("play"));
        QTRY_VERIFY(!playing());
        QVERIFY(!backend->equalizer()->isOpen());
    }

    void miniPlayerThemes() {
        meterFixture();
        auto *mini=window->findChild<QQuickWindow *>("miniPlayer");
        QVERIFY(mini);
        QVERIFY(mini->flags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(!window->flags().testFlag(Qt::FramelessWindowHint));
        QVERIFY(click("play"));
        QTRY_VERIFY(playing());
        QVERIFY(click("popPlayer"));
        QVERIFY(QTest::qWaitForWindowActive(mini));
        auto find=[&](const QString &name){return findItem(mini->contentItem(),name);};
        auto tap=[&](const QString &key, double at=.5){
            QTRY_COMPARE(mini->contentItem()->size(),QSizeF(mini->size()));
            auto *target=find(key);
            QVERIFY2(target,qPrintable(key));
            QPointF pt=target->boundingRect().center();
            pt.setX(target->width()*at);
            QTRY_VERIFY(QRect(QPoint(),mini->size()).contains(target->mapToScene(pt).toPoint()));
            QTest::mouseClick(mini,Qt::LeftButton,Qt::NoModifier,target->mapToScene(pt).toPoint());
            QTest::qWait(50);
        };
        auto shot=[&](const QString &name){
            const auto dir=qEnvironmentVariable("GEN_TRACKS_TEST_SHOTS");
            if(dir.isEmpty())return;
            QTest::mouseMove(mini,QPoint(2,2));
            QTest::qWait(270);
            QVERIFY(mini->grabWindow().save(dir+"/"+name+".png"));
        };
        const auto id=item("player")->property("idNow");
        tap("miniWave",.36);
        QTRY_VERIFY(item("player")->property("position").toDouble()>20);
        const QStringList names{"studio","amp","cassette","orbit","horizon","vinyl"};
        const auto dir=qEnvironmentVariable("GEN_TRACKS_TEST_SHOTS");
        QList<QImage> views;
        QSet<QSize> sizes;
        for(int i=0;i<names.size();++i) {
            tap("miniThemes");
            QTRY_VERIFY(find("miniSkin"+names[i]));
            if(i==0)shot("themes");
            tap("miniSkin"+names[i]);
            QTRY_COMPARE(mini->property("skinKey").toString(),names[i]);
            QTRY_VERIFY(find("miniTitle"));
            QCOMPARE(find("miniTitle")->property("text").toString(),"Night lights");
            QVERIFY(find("miniPlay")&&find("miniNext")&&find("miniWave"));
            QVERIFY(playing());
            QCOMPARE(item("player")->property("idNow"),id);
            QTRY_COMPARE(mini->size(),QSize(mini->property("panelWidth").toInt(),mini->property("panelHeight").toInt()));
            sizes.insert(mini->size());
            shot("theme-"+names[i]);
            if (!dir.isEmpty()) views << mini->grabWindow();
            tap("miniWave",.55);
            QTRY_VERIFY(item("player")->property("position").toDouble()>30);
            if (names[i]=="orbit") {
                tap("miniDial",.87);
                QTRY_VERIFY(item("player")->property("position").toDouble()<20);
                const QPoint right(qRound(mini->width()*.87),mini->height()/2);
                const QPoint bottom(mini->width()/2,qRound(mini->height()*.87));
                QTest::mousePress(mini,Qt::LeftButton,Qt::NoModifier,right);
                QTest::mouseMove(mini,bottom,35);
                QTest::mouseRelease(mini,Qt::LeftButton,Qt::NoModifier,bottom);
                QTRY_VERIFY(item("player")->property("position").toDouble()>29);
            }
            tap("miniWave",.36);
            QTRY_VERIFY(item("player")->property("position").toDouble()>20);
            QTRY_VERIFY(item("player")->property("position").toDouble()<29);
        }
        QCOMPARE(sizes.size(),6);
        if (!views.isEmpty()) {
            // A contact sheet of the real windows. Keep every skin at native scale.
            int w=0,h=0;
            for (const auto &v:views) w=qMax(w,v.width());
            const int margin=28;
            const QList<int> order{0,3,2,5,1,4};
            for(int i=0;i<6;i+=2)h+=qMax(views[order[i]].height(),views[order[i+1]].height())+margin;
            QImage sheet(2*w+3*margin,h+margin,QImage::Format_RGB32);
            sheet.fill(QColor("#191a20"));
            QPainter pen(&sheet);
            int y=margin;
            for(int i=0;i<6;i+=2) {
                const int row=qMax(views[order[i]].height(),views[order[i+1]].height());
                for(int column=0;column<2;++column) {
                    const auto &v=views[order[i+column]];
                    pen.drawImage(margin+(w+margin)*column+(w-v.width())/2,y+(row-v.height())/2,v);
                }
                y+=row+margin;
            }
            pen.end();
            QVERIFY(sheet.save(dir+"/mini-players.png"));
        }
        QTest::keyClick(mini,Qt::Key_T);
        QTRY_COMPARE(mini->property("skinKey").toString(),"studio");
        QTest::keyClick(mini,Qt::Key_2);
        QTRY_COMPARE(mini->property("skinKey").toString(),"amp");
        QTRY_COMPARE(last("draft")["value"].toMap()["listening"].toMap()["skin"].toString(),"amp");
        const auto saved=last("draft")["value"].toMap();
        QTest::keyClick(mini,Qt::Key_3);
        QTRY_COMPARE(mini->property("skinKey").toString(),"cassette");
        receive("draft",saved);
        QTRY_COMPARE(mini->property("skinKey").toString(),"amp");
        tap("miniPlay");
        QTRY_VERIFY(!playing());
        tap("miniMore");
        QTRY_VERIFY(find("miniControlshuffle"));
        tap("miniControlshuffle");
        QTRY_VERIFY(item("player")->property("shuffle").toBool());
        tap("miniControlrepeat");
        QTRY_COMPARE(item("player")->property("repeatMode").toInt(),1);
        tap("miniDone");
        tap("miniEq");
        QTRY_VERIFY(find("miniEqNext"));
        tap("miniEqNext");
        QTRY_VERIFY(find("miniEqSwitch")->property("on").toBool());
        shot("miniEq");
        QTest::keyClick(mini,Qt::Key_Escape);
        QTRY_VERIFY(find("miniWave"));
        tap("miniEq");
        tap("miniEqSwitch");
        QTest::keyClick(mini,Qt::Key_Escape);
        QTest::keyClick(mini,Qt::Key_Escape);
        QTRY_VERIFY(!mini->isVisible());
        QTRY_VERIFY(backend->spectrum()->levels().isEmpty());
    }

    void partyModeLoopsOnlyThePlayingQueue() {
        meterFixture();
        receive("draft",QVariantMap{{"volume",0.0},{"listening",QVariantMap{{"scene","halo"}}}});
        QVERIFY(click("playlist0"));
        page("playlist");
        auto *p=item("player");
        QVERIFY(p);
        QVERIFY(click("playerParty"));
        QTRY_VERIFY(item("partyStage"));
        QTRY_VERIFY(p->property("playing").toBool());
        QTRY_COMPARE(p->property("idNow").toInt(),2);
        QTRY_COMPARE(item("partyUpNext")->property("text").toString(),"Night lights");
        QTRY_COMPARE_WITH_TIMEOUT(backend->spectrum()->levels().size(),40,2800);
        QTest::mouseMove(window,QPoint(4,4));
        auto *stage=item("partyStage");
        for(const auto &scene:QStringList{"halo","silk","prism","terrain","nightlights","harbor",
                                         "lake","festival","eclipse","opal","warp","aurora"}) {
            QTRY_COMPARE(stage->property("effect").toString(),scene);
            capture("party-"+scene);
            QTest::keyClick(window,Qt::Key_V);
        }
        QCOMPARE(stage->property("effect").toString(),"halo");
        QVERIFY(click("sceneMenu"));
        QTRY_VERIFY(item("partyGallery"));
        QVERIFY(click("sceneprism"));
        QTRY_COMPARE(stage->property("effect").toString(),"prism");
        QTest::keyClick(window,Qt::Key_H);
        QTRY_VERIFY(!stage->property("controls").toBool());
        QTest::keyClick(window,Qt::Key_H);
        QTRY_VERIFY(stage->property("controls").toBool());
        QVERIFY(click("partyNext"));
        QTRY_COMPARE(p->property("idNow").toInt(),1);
        QCOMPARE(p->property("repeatMode").toInt(),0);
        QTRY_VERIFY(p->property("playing").toBool());
        QVERIFY(click("partyWave",.987));
        QTRY_COMPARE_WITH_TIMEOUT(p->property("idNow").toInt(),2,3200);
        QTRY_VERIFY(p->property("playing").toBool());
        QVERIFY(click("partyEq"));
        QTRY_VERIFY(popup("equalizerDialog"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!popup("equalizerDialog"));
        QTRY_VERIFY(window->property("dialogDepth").toInt()==0);
        QVERIFY(item("partyStage"));
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!p->property("playing").toBool());
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!item("partyStage"));
        QCOMPARE(p->property("repeatMode").toInt(),0);
        QVERIFY(!playing());
        QTRY_VERIFY(backend->spectrum()->levels().isEmpty());
        QTest::keyClick(window,Qt::Key_F11);
        QTRY_VERIFY(item("nowPlaying"));
        QVERIFY(click("stageParty"));
        QTRY_VERIFY(item("partyStage"));
        QCOMPARE(item("partyStage")->property("effect").toString(),"prism");
        QTRY_VERIFY(p->property("playing").toBool());
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("nowPlaying"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!item("nowPlaying"));
        QVERIFY(playing());
        QVERIFY(click("popPlayer"));
        auto *mini=window->findChild<QQuickWindow *>("miniPlayer");
        QVERIFY(QTest::qWaitForWindowActive(mini));
        QTest::keyClick(mini,Qt::Key_F10);
        QTRY_VERIFY(item("partyStage"));
        QVERIFY(!mini->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(window));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(mini->isVisible());
        QVERIFY(playing());
    }
    void partyStaysInChangingPlaylist() {
        auto update=[&](const QVariantList &members) {
            tracks["playlists"]=QVariantList{QVariantMap{{"id",7},{"name","Fresh takes"},
                {"rule",QVariantMap{{"rating",4}}},{"members",members}}};
            receive("library",tracks);
        };
        update({2,1});
        auto *bar=item("player");
        QVERIFY(bar);
        QVERIFY(click("playlist0"));
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Party mode"));
        QTRY_VERIFY(item("partyStage"));
        QTRY_VERIFY(playing());
        QCOMPARE(bar->property("idNow").toInt(),2);
        update({5});
        QTRY_VERIFY(item("partyUpNext"));
        QCOMPARE(item("partyUpNext")->property("text").toString(),"First rain");
        QVERIFY(click("partyNext"));
        QTRY_COMPARE(bar->property("idNow").toInt(),5);
        QTRY_VERIFY(playing());
        update({});
        QTRY_VERIFY(!item("partyStage"));
        QVERIFY(!playing());
        QCOMPARE(bar->property("idNow").toInt(),0);
    }

    void partyCanRotateWithoutInput() {
        receive("draft",QVariantMap{{"volume",0.0},{"listening",QVariantMap{{"scene","halo"}}}});
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("partyStage"));
        QTRY_VERIFY(playing());
        auto *stage=item("partyStage");
        auto *timer=stage->findChild<QObject *>("partyRotation");
        QVERIFY(timer);
        QCOMPARE(timer->property("interval").toInt(),30000);
        QVERIFY(!timer->property("running").toBool());
        QVERIFY(click("partyAuto"));
        QTRY_VERIFY(timer->property("running").toBool());
        QTRY_VERIFY(last("draft")["value"].toMap()["listening"].toMap()["autoScenes"].toBool());
        QTest::keyClick(window,Qt::Key_H);
        QVERIFY(!stage->property("controls").toBool());
        QVERIFY(QMetaObject::invokeMethod(timer,"triggered"));
        QCOMPARE(stage->property("effect").toString(),"silk");
        QVERIFY(!stage->property("controls").toBool());
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!timer->property("running").toBool());
        QTest::keyClick(window,Qt::Key_A);
        QVERIFY(!item("partyAuto")->property("active").toBool());
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(playing());
        QVERIFY(!timer->property("running").toBool());
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(!item("partyStage"));
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("partyStage"));
        QCOMPARE(item("partyStage")->property("effect").toString(),"silk");
        for(const auto key:{Qt::Key_9,Qt::Key_0,Qt::Key_Minus,Qt::Key_Equal}){
            QTest::keyClick(window,Qt::Key_A);
            QTRY_VERIFY(item("partyAuto")->property("active").toBool());
            QTest::keyClick(window,key);
            QTRY_VERIFY(!item("partyAuto")->property("active").toBool());
        }
    }

    void partyGalleryAndScenes() {
        meterFixture();
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(item("partyStage"));
        QTRY_VERIFY(playing());
        auto *stage=item("partyStage");
        auto *canvas=item("partyCanvas");
        QVERIFY(canvas);
        QCOMPARE(stage->property("effect").toString(),"eclipse");
        QTest::keyClick(window,Qt::Key_G);
        QTRY_VERIFY(item("partyGallery"));
        QVERIFY(!stage->property("live").toBool());
        const QStringList names{"eclipse","opal","warp","aurora","halo","silk","prism","terrain",
                                "nightlights","harbor","lake","festival"};
        for(const auto &scene:names) QVERIFY(item("scene"+scene));
        QTest::mouseMove(window,QPoint(4,4));
        capture("visuals");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!item("partyGallery"));
        QTRY_VERIFY(stage->property("live").toBool());
        QTest::keyClick(window,Qt::Key_G);
        QTRY_VERIFY(item("partyGallery"));
        const int columns=item("partyGallery")->property("columns").toInt();
        QTest::keyClick(window,Qt::Key_Right);
        QTest::keyClick(window,Qt::Key_Down);
        QTRY_COMPARE(item("partyGallery")->property("cursor").toInt(),columns+1);
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_COMPARE(stage->property("effect").toString(),names[columns+1]);
        QTRY_VERIFY(!item("partyGallery"));
        QTest::keyClick(window,Qt::Key_H);
        QTRY_VERIFY(stage->property("quiet").toBool());
        QTest::qWait(410);
        QList<QImage> rendered;
        for(int i=0; i<names.size(); ++i) {
            const Qt::Key extra[]={Qt::Key_0,Qt::Key_Minus,Qt::Key_Equal};
            QTest::keyClick(window,i<9?Qt::Key(Qt::Key_1+i):extra[i-9]);
            QTRY_COMPARE(stage->property("effect").toString(),names[i]);
            QVERIFY(!stage->property("controls").toBool());
            if (i<4 && canvas->property("gpu").toBool()) {
                QTRY_VERIFY(item("partyFilm"));
                const double t=item("partyFilm")->property("seconds").toDouble();
                QTRY_VERIFY(item("partyFilm")->property("seconds").toDouble()>t);
            } else {
                QVERIFY(!item("partyFilm"));
            }
            // A reused shader pack can stay in the Qt Uncompiled state.
            // Exercise actual pixels, including the software renderer.
            if (i<4 || i>=8) {
                const auto frame=[&] {
                    return window->grabWindow().scaled(64,36,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
                };
                QTest::qWait(78);
                const auto a=frame();
                QVERIFY(!a.isNull());
                QTest::qWait(120);
                const auto b=frame();
                QVERIFY(!b.isNull());
                int bright=0, changed=0;
                for(int y=0;y<a.height();++y)for(int x=0;x<a.width();++x) {
                    if(qGray(a.pixel(x,y))>75)++bright;
                    if(a.pixel(x,y)!=b.pixel(x,y))++changed;
                }
                QVERIFY2(bright>55 && changed>10,qPrintable(names[i]+": "+
                    QString::number(bright)+" bright, "+QString::number(changed)+" changing"));
                // The automatic show opens on Harbor Gold.
                if(names[i]=="nightlights")continue;
                for(const auto &previous:rendered) {
                    int different=0;
                    for(int y=0;y<a.height();++y)for(int x=0;x<a.width();++x)
                        if(qAbs(qGray(a.pixel(x,y))-qGray(previous.pixel(x,y)))>32)++different;
                    QVERIFY2(different>200,qPrintable(names[i]));
                }
                rendered<<a;
            }
            capture("art-"+names[i]);
        }
        QCOMPARE(rendered.size(),7);
        QTest::keyClick(window,Qt::Key_G);
        QTRY_VERIFY(item("partyGallery"));
        QVERIFY(click("sceneopal"));
        QTRY_COMPARE(stage->property("effect").toString(),"opal");
        QVERIFY(!item("partyGallery"));
        QVERIFY(stage->property("controls").toBool());
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!stage->property("live").toBool());
        if (auto *film=item("partyFilm")) {
            const auto frozen=film->property("seconds");
            QTest::qWait(110);
            QCOMPARE(film->property("seconds"),frozen);
        }
    }

    void partyStartsPlaylistWithReducedMotion() {
        receive("draft",QVariantMap{{"volume",0.0},{"motion",false},
            {"listening",QVariantMap{{"scene","oldscene"},{"skin","unknown"},{"autoScenes",true}}}});
        QVERIFY(click("play"));
        QTRY_VERIFY(playing());
        auto *p=item("player");
        QCOMPARE(p->property("idNow").toInt(),1);
        QVERIFY(click("playlist0"));
        page("playlist");
        QVERIFY(click("playlistOptions"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("Party mode"));
        QTRY_VERIFY(item("partyStage"));
        QTRY_COMPARE(p->property("idNow").toInt(),2);
        QTRY_VERIFY(p->property("playing").toBool());
        QCOMPARE(p->property("sourcePlaylist").toInt(),7);
        QVERIFY(!window->property("meters").toBool());
        QVERIFY(!item("partyStage")->property("live").toBool());
        QVERIFY(!item("partyAuto"));
        QVERIFY(backend->spectrum()->levels().isEmpty());
        QCOMPARE(item("partyStage")->property("effect").toString(),"eclipse");
        QTest::keyClick(window,Qt::Key_F10);
        QTRY_VERIFY(!item("partyStage"));
        QVERIFY(playing());
    }
    void compactPlayerSharesPlayback() {
        auto *mini=window->findChild<QQuickWindow *>("miniPlayer");
        QVERIFY(mini&&!mini->isVisible());
        QVERIFY(click("play"));
        QTRY_VERIFY(playing());
        QVERIFY(click("timeline",0.5));
        QTRY_VERIFY(item("player")->property("position").toDouble()>26);
        QVERIFY(click("popPlayer"));
        QVERIFY(QTest::qWaitForWindowExposed(mini));
        QVERIFY(QTest::qWaitForWindowActive(mini));
        QTRY_COMPARE(QGuiApplication::focusWindow(),mini);
        QTRY_VERIFY(findItem(mini->contentItem(),"miniPlay"));
        auto tap=[&](QString key){
            auto *target=findItem(mini->contentItem(),key);
            QVERIFY(target);
            const QPoint pos=target->mapToScene(target->boundingRect().center()).toPoint();
            QTest::mouseClick(mini,Qt::LeftButton,Qt::NoModifier,pos);
        };
        tap("miniPlay");
        QTRY_VERIFY(!playing());
        QVERIFY(item("player")->property("position").toDouble()>26);
        auto first=item("player")->property("idNow");
        const auto dir=qEnvironmentVariable("GEN_TRACKS_TEST_SHOTS");
        if(!dir.isEmpty()){
            QTest::qWait(110);
            QVERIFY(mini->grabWindow().save(dir+"/mini.png"));
        }
        tap("miniNext");
        QTRY_VERIFY(playing());
        QVERIFY(first!=item("player")->property("idNow"));
        QTest::keyClick(mini,Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(!playing(),900);
        QTest::keyClick(mini,Qt::Key_Space);
        QTRY_VERIFY_WITH_TIMEOUT(playing(),900);
        QTest::keyClick(mini,Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!mini->isVisible(),900);
        QVERIFY(playing());
    }
    void timeLyricLinesAndReadAFile() {
        QTest::keyClick(window,Qt::Key_L,Qt::ControlModifier|Qt::ShiftModifier);
        QTRY_VERIFY(popup("timingDialog"));
        auto *dialog=window->findChild<QObject *>("timingDialog");
        auto *wave=item("timeWave");
        QVERIFY(dialog&&wave);
        const auto area=wave->mapRectToScene(wave->boundingRect());
        for(double at:{11.111,58.888,0.}){
            QVERIFY(dialog->setProperty("resumeAt",at));
            QTest::qWait(40);
            QCOMPARE(wave->mapRectToScene(wave->boundingRect()),area);
        }
        QVERIFY(click("loadLrc"));
        const QString file=temp.filePath("lyric words.txt");
        emit picker.openSelected({QUrl::fromLocalFile(file)});
        QTRY_COMPARE(last("readLyrics").value("path").toString(),file);
        backend->receive({{"event","lyricsRead"},{"path",file},{"text","First line\nSecond line"}});
        auto *words=item("timingTextInput");
        QVERIFY(words);
        QTRY_COMPARE(words->property("text").toString(),"First line\nSecond line");
        QVERIFY(click("stampLine"));
        QVERIFY(click("timeWave",.5));
        control(Qt::Key_Return);
        auto text=words->property("text").toString();
        QVERIFY2(text.startsWith("[00:00.000]First line\n[00:3"),qPrintable(text));
        QVERIFY(text.endsWith("]Second line"));
        control(Qt::Key_Space);
        QTRY_VERIFY(dialog->property("playing").toBool());
        capture("timing");
        QVERIFY(click("timingDialogAccept"));
        QTRY_COMPARE(last("setLyrics").value("text").toString(),text);
        backend->receive({{"event","edited"},{"id",1},{"fields",QVariantMap{{"cues",QVariantList{}}}}});
        QTRY_VERIFY(!modal());
        QVERIFY(last("played").isEmpty());
    }
    void fullScreenAudioAndTimedLines() {
        auto songs=tracks.value("tracks").toList();
        auto first=songs[0].toMap();
        auto m=first["meta"].toMap();
        m["cues"]=QVariantList{
            QVariantMap{{"ms",0},{"text","First line"}},
            QVariantMap{{"ms",15000},{"text","Second line"}},
            QVariantMap{{"ms",30000},{"text","Third line"}},
            QVariantMap{{"ms",45000},{"text","Fourth line"}}
        };
        first["meta"]=m;
        songs[0]=first;
        tracks["tracks"]=songs;
        receive("library",tracks);
        auto *player=item("player");
        QTest::keyClick(window,Qt::Key_F11);
        QTRY_VERIFY_WITH_TIMEOUT(item("nowPlaying"),2200);
        auto *stage=item("nowPlaying");
        QCOMPARE(stage->property("line").toInt(),0);
        QVERIFY(item("stageLyrics"));
        QVERIFY(click("stagePlay"));
        QTRY_VERIFY_WITH_TIMEOUT(player->property("playing").toBool(),2500);
        QTRY_COMPARE_WITH_TIMEOUT(backend->spectrum()->levels().size(),40,3000);
        QVERIFY(click("stageWave",.56));
        QTRY_COMPARE_WITH_TIMEOUT(stage->property("line").toInt(),2,1700);
        capture("singAlong");
        QTest::keyClick(window,Qt::Key_Space);
        QTRY_VERIFY(!player->property("playing").toBool());
        QVERIFY(click("visualizer"));
        QTRY_VERIFY(backend->spectrum()->levels().isEmpty());
        QVERIFY(click("showWords"));
        QTRY_VERIFY(!item("stageLyrics"));
        QVERIFY(click("stageNext"));
        QTRY_COMPARE(player->property("idNow").toInt(),2);
        // The track ID changes before the asynchronous audio backend starts.
        // Verify playback on both sides of the full-screen transition.
        QTRY_VERIFY_WITH_TIMEOUT(playing(),2500);
        capture("theater");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY_WITH_TIMEOUT(!item("nowPlaying"),1500);
        QTRY_VERIFY(item("player"));
        QVERIFY(playing());
        QVERIFY(backend->spectrum()->levels().isEmpty());
    }
    void previewAndSaveAppearance() {
        control(Qt::Key_2);
        page("all");
        QTRY_VERIFY(item("track0"));
        const auto oldHeight=item("track0")->height();
        control(Qt::Key_Period);
        QTRY_VERIFY(popup("appearanceDialog"));
        QVERIFY(click("swatch-mint"));
        QVERIFY(click("appearanceSkinorbit"));
        QVERIFY(click("density0"));
        QTRY_VERIFY(item("track0")->height()<oldHeight);
        QTRY_COMPARE(window->property("accentStyle").toString(),"mint");
        capture("appearance");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QTRY_COMPARE(window->property("accentStyle").toString(),"system");
        QTRY_COMPARE(item("track0")->height(),oldHeight);
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("appearanceSettings"));
        QTRY_VERIFY(popup("appearanceDialog"));
        QVERIFY(click("roundControls"));
        QVERIFY(click("reduceMotion"));
        QVERIFY(click("swatch-sky"));
        QVERIFY(click("appearanceSkinvinyl"));
        QVERIFY(click("density2"));
        QVERIFY(click("interfaceSize"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("110%"));
        QTRY_COMPARE(window->property("interfaceZoom").toInt(),110);
        QTRY_VERIFY(item("track0")->height()>oldHeight);
        QVERIFY(click("appearanceDialogAccept"));
        QTRY_VERIFY(!popup("appearanceDialog"));
        QVERIFY(popup("settingsDialog"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        const auto saved=last("draft").value("value").toMap();
        QCOMPARE(saved.value("density").toInt(),1);
        QCOMPARE(saved.value("zoom").toInt(),110);
        QCOMPARE(saved.value("accentStyle").toString(),"sky");
        QCOMPARE(saved.value("listening").toMap().value("skin").toString(),"vinyl");
        QVERIFY(saved.value("rounded").toBool());
        QVERIFY(saved.contains("motion")&&!saved.value("motion").toBool());
        backend->receive({{"event","draft"},{"value",QVariantMap{{"density",20},{"accentStyle","obsolete"}}}});
        QTRY_COMPARE(window->property("density").toInt(),0);
        QTRY_COMPARE(window->property("accentStyle").toString(),"system");
        QVERIFY(window->property("motion").toBool());
        backend->receive({{"event","draft"},{"value",saved}});
        QTRY_COMPARE(window->property("density").toInt(),1);
        QCOMPARE(window->property("interfaceZoom").toInt(),110);
        QTRY_COMPARE(window->property("accentStyle").toString(),"sky");
        QVERIFY(!window->property("motion").toBool());
    }
    void trackToolMenus() {
        window->resize(760,590);
        control(Qt::Key_2);
        page("all");
        QTRY_VERIFY(item("track0More"));
        QVERIFY(click("track0More"));
        QTRY_VERIFY(popup("options"));
        auto *menu=window->findChild<QObject *>("options");
        QVERIFY(menu);
        QVERIFY(menu->property("y").toInt()>=0);
        QVERIFY(menu->property("height").toInt()+menu->property("y").toInt()<=window->height());
        capture("compactMenu");
        QVERIFY(clickOption("Audio tools"));
        QTRY_VERIFY(item("menuBack"));
        capture("audioTools");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!item("menuBack"));
        QVERIFY(popup("options"));
        QTest::keyClick(window,Qt::Key_Right);
        QTRY_VERIFY(item("menuBack"));
        QTest::keyClick(window,Qt::Key_Left);
        QTRY_VERIFY(!item("menuBack"));
        QVERIFY(clickOption("Audio tools"));
        QTRY_VERIFY(item("menuBack"));
        QVERIFY(click("menuBack"));
        QTRY_VERIFY(!item("menuBack"));
        QVERIFY(clickOption("Audio tools"));
        QTRY_VERIFY(item("menuBack"));
        QVERIFY(clickOption("Edit audio"));
        QTRY_VERIFY(popup("audioEdit"));
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
    }
    void searchBothMetadataAndTimedLyrics() {
        auto songs=tracks["tracks"].toList();
        auto imported=songs.at(2).toMap();
        auto meta=imported["meta"].toMap();
        meta["cues"]=QVariantList{QVariantMap{{"ms",1250},{"text","Apricot"}}};
        imported["meta"]=meta;
        auto details=recipe;
        details["model"]="";
        imported["recipe"]=details;
        imported["source"]="import";
        songs[2]=imported;
        tracks["tracks"]=songs;
        receive("library",tracks);
        window->resize(760,590);
        control(Qt::Key_2);
        page("all");
        QTRY_VERIFY(item("modelFilter"));
        QVERIFY(click("modelFilter"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice4"));
        QTRY_COMPARE(item("trackList")->property("count").toInt(),1);
        QTRY_VERIFY(!modal());
        control(Qt::Key_K);
        QTRY_VERIFY(item("search")->hasActiveFocus());
        type("apricot dawn");
        QTRY_COMPARE(item("search")->property("text").toString(),"apricot dawn");
        QTRY_COMPARE(item("trackList")->property("count").toInt(),1);
        capture("findImported");
        QVERIFY(click("saveSearch"));
        QTRY_VERIFY(popup("smartDialog"));
        QCOMPARE(item("smartSearch")->property("text").toString(),"apricot dawn");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        control(Qt::Key_K);
        QTRY_VERIFY(item("search")->hasActiveFocus());
        QVERIFY(item("track0")->property("track").toMap().value("id").toInt()==3);
        QTest::keyClick(window,Qt::Key_M,Qt::ControlModifier|Qt::ShiftModifier);
        capture("smartFromText");
        QTRY_VERIFY(popup("smartDialog"));
        type("keepers");
        QVERIFY(click("smartDialogAccept"));
        const auto rule=last("smart").value("rule").toMap();
        QCOMPARE(rule.value("model").toString(),"import");
        QCOMPARE(rule.value("text").toString(),"apricot dawn");
    }
    void cloudSettingsAndUsage() {
        window->resize(1360,890);
        enableCloud();
        control(Qt::Key_Comma);
        QTRY_VERIFY(popup("settingsDialog"));
        QVERIFY(click("settingsPane3"));
        QTRY_VERIFY(item("apiKeylyria"));
        for(const auto &p:QStringList{"ace","lyria","elevenlabs","openrouter"}) {
            auto *edit=item("apiKey"+p);
            QVERIFY(edit);
            QCOMPARE(edit->property("echoMode").toInt(),2);
            QCOMPARE(edit->property("passwordMaskDelay").toInt(),0);
            account(p,p=="lyria",p=="lyria");
        }
        account("hermes");
        capture("cloudSettings");
        QCOMPARE(item("navCloud")->property("symbol").toString(),"cloud-check");
        QVERIFY(click("apiKeyace"));
        type("testmarker");
        QVERIFY(click("manageKeyace"));
        QTRY_VERIFY(item("apiKeyace")->property("text").toString().isEmpty());
        account("ace",true,false);
        QVERIFY(click("manageKeyace"));
        QCOMPARE(last("cloud")["operation"].toString(),"test");
        account("ace");
        QVERIFY(click("removeKeyace"));
        QTRY_VERIFY(popup("confirm"));
        QVERIFY(click("confirmAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QCOMPARE(last("cloud")["operation"].toString(),"remove");
        account("ace",false,false);
        for (const auto &m : std::as_const(commands))
            QVERIFY(!QJsonDocument::fromVariant(m).toJson().contains("testmarker"));
        QVERIFY(click("settingsDialogExtra"));
        QTRY_VERIFY(popup("cloudUsage"));
        auto since=last("cloudUsage")["since"];
        auto sampleUsage=[](QString id,QString model,int requests,int complete,int audio,double cents,int estimate,int tokens){
            return QVariantMap{{"model",model},{"provider",id},{"requests",requests},{"completed",complete},
               {"seconds",audio},{"tokens",tokens},{"failed",requests-complete},{"estimated",estimate?complete:0},
               {"estimatedCents",estimate},{"priced",cents>0?complete:0},{"reportedCents",cents},{"active",0},
               {"canceled",0},{"credits",0},{"creditCount",0}};
        };
        QVariantList usage{sampleUsage("lyria","lyria-4",6,5,610,0,50,0),
            sampleUsage("ace","ace-cloud-1.1",3,3,375,45,0,0),
            sampleUsage("openrouter","qwen/qwen3.5-flash-02-23",2,2,0,0.0256,0,1304)};
        auto textUsage=usage.last().toMap();
        textUsage["inputTokens"]=390;
        textUsage["outputTokens"]=914;
        usage.last()=textUsage;
        receive("cloudUsage",QVariantMap{{"since",since},{"models",usage}});
        account("openrouter");
        QTRY_COMPARE(item("usageMetric0")->property("text").toString(),"11");
        QCOMPARE(item("usageMetric1")->property("text").toString(),"8");
        QCOMPARE(item("usageMetric2")->property("text").toString(),"16:25");
        QVERIFY(item("usageCost2")->property("text").toString().contains("0.000256"));
        capture("cloudUsage");
        QVERIFY(click("usageProvider"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice2"));
        QTRY_COMPARE(item("usageMetric0")->property("text").toString(),"6");
        QVERIFY(click("usagePeriod"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice3"));
        QTRY_COMPARE(last("cloudUsage")["since"].toLongLong(),0LL);
        QVERIFY(click("cloudUsageAccept"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(click("apiKeyopenrouter"));
        type("testmarker");
        QVERIFY(click("settingsDialogAccept"));
        account("openrouter",true,false);
        QTRY_VERIFY(!modal());
        QVERIFY(last("settings").isEmpty());
        for (const auto &m : std::as_const(commands))
            QVERIFY(!QJsonDocument::fromVariant(m).toJson().contains("testmarker"));
        QVERIFY(click("navCloud"));
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("apiKeyopenrouter"));
    }

    void cloudRecoveryOnly() {
        window->resize(1360,890);
        enableCloud();
        account("lyria");
        auto r=recipe;
        r["model"]="lyria-4";
        r["reference"]=QVariantMap{{"path",sample},{"title","Reference"}};
        QVariantList jobs{QVariantMap{{"id",401},{"recipe",r},{"state","failed"},{"can_recover",true},
            {"number",1},{"total",1},{"batch",401},{"progress",0.5},{"error","Connection interrupted"}}};
        receive("queue",QVariantMap{{"jobs",jobs},{"paused",false}});
        QVERIFY(click("navQueue"));
        QTRY_VERIFY(item("job0Retry"));
        QVERIFY(click("job0Retry"));
        QTRY_VERIFY(popup("cloudConfirm"));
        QVERIFY(!item("allowUpload") || !item("allowUpload")->isVisible());
        QVERIFY(!item("batchEstimate") || !item("batchEstimate")->isVisible());
        QVERIFY(item("cloudConfirmAccept")->isEnabled());
        capture("cloudRecovery");
        QVERIFY(click("cloudConfirmAccept"));
        QTRY_COMPARE(last("retry").value("id").toInt(),401);
        QVERIFY(last("retry").value("recover_only").toBool());
        QVERIFY(!last("retry").value("allow_reference_upload").toBool());
    }

    void cloudConsentAndClip() {
        window->resize(1360,890);
        enableCloud();
        QVERIFY(click("promptInput"));
        type("mountain dusk");
        QVERIFY(click("countPlus"));
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        capture("cloudModelMenu");
        QVERIFY(click("choice4"));
        QTRY_VERIFY(item("menuBack"));
        capture("cloudModels");
        QVERIFY(click("choice6"));
        QTRY_VERIFY(!modal());
        auto *studio=item("studio");
        QCOMPARE(studio->property("modelId").toString(),"lyria-4");
        QCOMPARE(last("cloud")["provider"],"lyria");
        account("lyria");
        QVERIFY(click("modelSettings"));
        QTRY_VERIFY(popup("detailsDialog"));
        QVERIFY(!item("seedField"));
        capture("cloudOptions");
        QVERIFY(click("detailsDialogAccept"));
        QTRY_VERIFY(!modal());
        control(Qt::Key_R);
        QTRY_VERIFY(popup("referenceDialog"));
        QVERIFY(click("refTrack0"));
        QVERIFY(click("excerpt"));
        QVERIFY(click("referenceStartPlus"));
        capture("cloudRef");
        QVERIFY(click("referenceDialogAccept"));
        QTRY_VERIFY(!modal());
        QCOMPARE(studio->property("modelId").toString(),"lyria-4");
        QVERIFY(click("generate"));
        QTRY_VERIFY(popup("cloudConfirm"));
        QVERIFY(last("generate").isEmpty());
        QVERIFY(!item("cloudConfirmAccept")->isEnabled());
        QCOMPARE(item("batchEstimate")->property("text").toString(),"$0.20");
        QVERIFY(click("allowUpload"));
        capture("cloudConfirm");
        QVERIFY(click("cloudConfirmAccept"));
        QTRY_VERIFY(!modal());
        const auto request=last("generate");
        QVERIFY(request["allow_cloud"].toBool());
        QVERIFY(request["allow_reference_upload"].toBool());
        QCOMPARE(request["count"].toInt(),2);
        const auto r=request["recipe"].toMap();
        QVERIFY(r.value("seed").isNull());
        QVERIFY(r.value("settings").isNull());
        QCOMPARE(r["reference"].toMap()["path"],sample);
    }

    void openRouterWriting() {
        window->resize(1360,890);
        enableCloud();
        QVERIFY(click("promptInput"));
        type("river at night");
        QVERIFY(click("enhanceOptions"));
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(click("assistantModel"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(clickOption("OpenRouter"));
        QTRY_VERIFY(item("chooseWriter"));
        account("openrouter");
        QVERIFY(click("chooseWriter"));
        QTRY_VERIFY(popup("routerPicker"));
        QVERIFY(!last("routerModels").isEmpty());
        QVariantList rules;
        for (const auto &id:QStringList{"openrouter/free","qwen/qwen3.5-flash-02-23","arcee-ai/trinity-large-preview:free","google/gemini-2.5-flash-lite"}) {
            bool free=id.endsWith("free");
            rules<<QVariantMap{{"name",id.section('/',1)},{"id",id},{"input",0.25},{"output",0.7},{"free",free}};
        }
        backend->receive({{"event","routerModels"},{"models",rules}});
        QTRY_VERIFY(item("routerModel1"));
        capture("routerPicker");
        QVERIFY(click("routerFree"));
        QVERIFY(click("routerQuery"));
        type("qwen/qwen3.5-flash-02-23");
        QTRY_VERIFY(!item("routerModel0"));
        QVERIFY(!item("routerPickerAccept") || !item("routerPickerAccept")->isVisible());
        QTest::keyClick(window,Qt::Key_Return);
        QTRY_VERIFY(popup("routerPicker"));
        QVERIFY(click("routerFree"));
        QTRY_VERIFY(item("routerModel0"));
        QTRY_VERIFY(!item("routerModel1"));
        QVERIFY(click("routerModel0"));
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QVERIFY(last("local").isEmpty());
        QTRY_VERIFY(item("writerRate"));
        QVERIFY(item("writerRate")->property("text").toString().contains("$0.25"));
        QVERIFY(item("writerRate")->property("text").toString().contains("$0.7"));
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(last("local").isEmpty());
        const auto pref=last("draft")["value"].toMap()["promptWriter"].toMap();
        QCOMPARE(pref["writer"].toString(),"openrouter");
        QCOMPARE(pref["model"].toString(),"qwen/qwen3.5-flash-02-23");
        control(Qt::Key_J);
        QTRY_VERIFY(popup("assistDialog"));
        QVERIFY(last("local").isEmpty());
        QCOMPARE(item("assistDialogAccept")->property("text").toString(),"Send to OpenRouter");
        capture("routerPrompt");
        QVERIFY(click("assistDialogAccept"));
        auto job=last("local");
        auto task=job["task"].toMap();
        QCOMPARE(task["kind"],"enhance");
        auto request=task["request"].toMap();
        QCOMPARE(request["model"],"qwen/qwen3.5-flash-02-23");
        QVERIFY(request["allow_cloud"].toBool());
        QCOMPARE(request["prompt"],"river at night");
        QVERIFY(!request.contains("lyrics"));
        QCOMPARE(request["writer"].toString(),"openrouter");
        QCOMPARE(request["target"].toMap()["model"].toString(),"flash");
        backend->receive({{"event","localResult"},{"token",job["token"]},{"value",QVariantMap{
             {"model",request["model"]},{"caption","Liquid piano, wooden percussion and a late night pulse."},{"tokens",128},{"cost",0.000143}}}});
        QTRY_VERIFY(item("textUsage"));
        QVERIFY(item("textUsage")->property("text").toString().contains("$0.000143"));
        QCOMPARE(item("studio")->property("prompt").toString(),"river at night");
        capture("routerResult");
        QVERIFY(click("assistDialogAccept"));
        QTRY_VERIFY(!modal());
        QVERIFY(item("studio")->property("prompt").toString().startsWith("Liquid"));
    }

    void cloudModelsNoBillingByDefault() {
        enableCloud();
        QVERIFY(click("promptInput"));
        type("ticking clocks");
        QVERIFY(click("model"));
        QTRY_VERIFY(popup("options"));
        QVERIFY(click("choice4"));
        QTRY_VERIFY(item("menuBack"));
        QVERIFY(click("choice8"));
        QTRY_VERIFY(!modal());
        auto *studio=item("studio");
        QCOMPARE(studio->property("modelId").toString(),"lyria-clip");
        QCOMPARE(studio->property("seconds").toInt(),30);
        account("lyria",false,false);
        control(Qt::Key_Return);
        QTRY_VERIFY(popup("cloudConfirm"));
        QVERIFY(last("generate").isEmpty());
        QVERIFY(click("cloudConfirmAccept"));
        QTRY_VERIFY(popup("settingsDialog"));
        QTRY_VERIFY(item("apiKeylyria"));
        account("lyria");
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_COMPARE(window->property("dialogDepth").toInt(),1);
        QTest::keyClick(window,Qt::Key_Escape);
        QTRY_VERIFY(!modal());
        QVERIFY(last("generate").isEmpty());
    }
};
QTEST_MAIN(StudioTests)
#include "studio_tests.moc"
