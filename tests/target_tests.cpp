#include "core/Engine.hpp"
#include "core/PlatformDryRun.hpp"
#include "core/ScriptIO.hpp"
#include "core/TargetFinder.hpp"
#include <QCoreApplication>
#include <QPainter>
#include <QTimer>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

using namespace openamk;
namespace {

#define REQUIRE(expr) do { if (!(expr)) throw std::runtime_error(std::string("Line ")+std::to_string(__LINE__)+" " #expr); } while(false)

class Sequence final : public IScreenCapturer {
public:
    QVector<QImage> frames;
    qsizetype i=0;
    QRect virtualScreenGeometry() const override { return frames.at(0).rect(); }
    double devicePixelRatio() const override { return 1; }
    QImage capture(const QRect& rect) override {
        const auto& frame=frames.at(qMin(i++, frames.size()-1));
        return rect.isEmpty()?frame:frame.copy(rect);
    }
};

QImage tile(int size,QColor color) {
    QImage im(size,size,QImage::Format_ARGB32);
    im.fill(color);
    im.setPixelColor(2,2,Qt::white);
    return im;
}

void matching() {
    const auto target=tile(9,Qt::red), marker=tile(5,Qt::blue);
    auto scene=[&](int x,bool marked=true) {
        QImage canvas(200,100,QImage::Format_ARGB32);
        canvas.fill(Qt::black);
        QPainter p(&canvas);
        p.drawImage(15,25,target);
        if (x>=0) {
            p.drawImage(x,25,target);
            if (marked) p.drawImage(x+14,27,marker);
        }
        p.drawImage(153,25,target);
        return canvas;
    };
    const auto frame=scene(72);
    {
        auto similar=frame;
        similar.setPixelColor(15,25,QColor(200,20,20));
        TargetQuery query;
        query.primary.minSimilarity=.95;
        auto first=locateTarget(similar,similar.rect(),target,{},query);
        query.countAll=true;
        auto counted=locateTarget(similar,similar.rect(),target,{},query);
        REQUIRE(first.match.center==QPoint(19,29) && first.match.center==counted.match.center);
        REQUIRE(counted.count==3);
    }
    using N=TargetQuery::Neighbor;
    TargetQuery q;
    q.primary.minSimilarity=1.;
    q.neighborSimilarity=1.;
    q.neighbor=N::Required;
    q.radius=12;
    q.countAll=true;
    auto find=[&] {return locateTarget(frame,frame.rect(),target,marker,q);};
    auto r=find();
    REQUIRE(r.count==1 && r.match.center==QPoint(76,29) && r.marker==QPoint(88,29));
    q.radius=11;
    REQUIRE(!find().match.found);
    q.radius=12;
    q.neighbor=N::Excluded;
    r=find();
    REQUIRE(r.count==2 && r.match.center==QPoint(19,29));
    q.index=2;
    REQUIRE(find().match.center==QPoint(157,29));
    q.index=3;
    REQUIRE(!find().match.found && find().count==2);
    q.index=1;
    QImage blank(5,5,QImage::Format_ARGB32);
    blank.fill(Qt::transparent);
    REQUIRE(!locateTarget(frame,frame.rect(),target,blank,q).match.found);
    blank.setPixelColor(0,0,Qt::white);
    q.neighborCircularMask=true;
    REQUIRE(!q.acceptsMarker(blank));
    q.neighborCircularMask=false;
    REQUIRE(q.acceptsMarker(blank));
    // The target gains a marker. A second unmarked object inside maxJump
    // must not inherit the click. A tie is also ambiguous.
    auto pair=frame;
    { QPainter painter(&pair); painter.drawImage(48,25,target); }
    REQUIRE(!locateTarget(pair,pair.rect(),target,marker,q,QPoint(75,29)).match.found);
    REQUIRE(!locateTarget(pair,pair.rect(),target,marker,q,QPoint(64,29)).match.found);
    q.neighbor=N::Required;
    REQUIRE(!locateTarget(pair,pair.rect(),target,marker,q,QPoint(52,29)).match.found);
    const auto scaled=locateTarget(frame,QRect(-50,30,100,50),target,marker,q);
    REQUIRE(scaled.match.center==QPoint(-12,45));
    q.onlyMoving=true;
    REQUIRE(!locateTarget(frame,frame.rect(),target,marker,q,{},frame).match.found);
    REQUIRE(locateTarget(frame,frame.rect(),target,marker,q,{},scene(69)).match.center==QPoint(76,29));
    REQUIRE(!locateTarget(frame,frame.rect(),target,marker,q,{},scene(21)).match.found);
    REQUIRE(!locateTarget(frame,frame.rect(),target,marker,q,{},scene(70),[]{return false;}).match.found);

    Action a;
    a.type=ActionType::SearchPicture;
    a.delayMs=0;
    a.params={{"imageId","A"},{"neighborImageId","B"},{"neighborMode","required"},
              {"neighborRadius",12},{"neighborSimilarity",100},{"similarity",100},
              {"trackMs",40},{"trackIntervalMs",20},{"maxJump",8},{"onlyMoving",true},
              {"varX","x"},{"varY","y"},{"varAngle","angle"},{"varCount","count"},
              {"roiX",5},{"roiY",10},{"roiW",190},{"roiH",68},{"offsetX",1},{"offsetY",-2},
              {"clickOnFound",true},{"onNotFound","stop"}};
    Script script;
    script.embeddedImages={{"A",VisionEngine::encodePng(target)},{"B",VisionEngine::encodePng(marker)}};
    script.actions={a};
    Script restored;
    REQUIRE(ScriptIO::deserializeFromJson(ScriptIO::serializeToJson(script),restored));
    REQUIRE(restored.embeddedImages==script.embeddedImages);
    auto dry=createDryRunPlatform();
    auto input=std::static_pointer_cast<DryRunInputInjector>(dry.input);
    auto screen=std::make_shared<Sequence>();
    dry.screen=screen;
    ScriptEngine engine(dry);
    auto run=[&](QVector<QImage> frames) {
        screen->frames=std::move(frames);
        screen->i=0;
        return engine.executeSync(restored);
    };
    auto res=run({scene(68),frame,scene(76),scene(80)});
    REQUIRE(res.success && res.finalVariables.value("x")=="85" && res.finalVariables.value("y")=="27");
    REQUIRE(res.finalVariables.value("angle")=="0" && res.finalVariables.value("count")=="1");
    REQUIRE(input->takeLog()==QStringList({"moveMouse(81,27)","moveMouse(85,27)","mouseClick(left)@(85,27)"}));
    for (const auto& lost:{scene(-1),scene(80,false),scene(100)}) {
        REQUIRE(!run({scene(68),frame,scene(76),lost}).success);
        REQUIRE(input->takeLog()==QStringList({"moveMouse(81,27)"}));
    }
    auto& params=restored.actions.first().params;
    params["trackMs"]=0;
    params["clickOnFound"]=false;
    params["moveOnFound"]=true;
    REQUIRE(run({scene(68),frame}).success);
    REQUIRE(input->takeLog()==QStringList({"moveMouse(77,27)"}));
    params["neighborMode"]="excluded";
    params["onlyMoving"]=false;
    params["matchIndex"]=2;
    REQUIRE(run({frame}).success);
    REQUIRE(input->takeLog()==QStringList({"moveMouse(158,27)"}));
    params["neighborImageId"]="missing";
    REQUIRE(!run({frame}).success);
    REQUIRE(input->takeLog().isEmpty());

    // An IF reads positions but never moves or clicks, even with conflicting parameters.
    restored.actions[0].type=ActionType::IfPictureExists;
    restored.actions[0].params["neighborImageId"]="B";
    restored.actions[0].params["trackMs"]=200;
    restored.actions[0].params["clickOnFound"]=true;
    Action end;
    end.type=ActionType::EndIf;
    restored.actions.append(end);
    REQUIRE(run({frame}).success);
    REQUIRE(input->takeLog().isEmpty());
    REQUIRE(engine.variables().value("x")=="158" && engine.variables().value("count")=="2");

    // Round neighbor marker with different corner background (e.g. game combat icon)
    QImage roundMark(11, 11, QImage::Format_ARGB32);
    roundMark.fill(Qt::magenta); // mismatched corners
    {
        QPainter mp(&roundMark);
        mp.setPen(Qt::NoPen);
        mp.setBrush(QColor(255, 165, 0));
        mp.drawEllipse(1, 1, 9, 9);
        mp.fillRect(5, 3, 2, 5, Qt::black);
    }
    QImage cleanMark = VisionEngine::applyCircularMask(roundMark);
    QImage bgScene(120, 80, QImage::Format_ARGB32);
    bgScene.fill(QColor(20, 30, 50));
    {
        QPainter sp(&bgScene);
        sp.drawImage(40, 30, target);
        sp.drawImage(52, 26, cleanMark);
    }
    TargetQuery qCirc;
    qCirc.primary.minSimilarity = 1.0;
    qCirc.neighbor = N::Excluded;
    qCirc.neighborSimilarity = 0.95;
    qCirc.radius = 24;
    qCirc.neighborCircularMask = false;
    // Without circular mask, mismatched magenta corners prevent marker detection, so target passes
    REQUIRE(locateTarget(bgScene, bgScene.rect(), target, roundMark, qCirc).match.found);
    // With circular mask, round marker IS detected -> target excluded, primaryCount == 1!
    qCirc.neighborCircularMask = true;
    const auto excludedRes = locateTarget(bgScene, bgScene.rect(), target, roundMark, qCirc);
    REQUIRE(!excludedRes.match.found && excludedRes.primaryCount == 1);

    // Relative MouseDrag & PlayOptions::repeatSeconds
    Script relScript;
    Action mv; mv.type = ActionType::MouseMove; mv.delayMs = 0; mv.params = {{"x", 100}, {"y", 200}};
    Action dr; dr.type = ActionType::MouseDrag; dr.delayMs = 0; dr.params = {{"button", "left"}, {"relative", true}, {"x2", 35}, {"y2", -15}};
    relScript.actions = {mv, dr};
    auto dry2 = createDryRunPlatform();
    auto inp2 = std::static_pointer_cast<DryRunInputInjector>(dry2.input);
    ScriptEngine eng2(dry2);
    PlayOptions opts2;
    opts2.repeatCount = 1;
    opts2.repeatSeconds = 5;
    REQUIRE(eng2.executeSync(relScript, opts2).success);
    REQUIRE(inp2->cursorPos() == QPoint(135, 185));
    // The limit in seconds must also interrupt a single long recording.
    Action record;
    record.type=ActionType::PlayRecord;
    record.delayMs=0;
    for (int i=1;i<=700;i++) {
        RecordedEvent ev;
        ev.x=i;
        ev.delayMs=2;
        record.recordedEvents.append(ev);
    }
    relScript.actions={record};
    opts2.repeatSeconds=1;
    REQUIRE(eng2.executeSync(relScript,opts2).success);
    REQUIRE(eng2.state()==EngineState::Completed && inp2->cursorPos().x()<700);

    // Wave 2 (M-17): Multi-variant merging + NMS deduplication + matchIndex / closest tracking
    {
        const auto var1 = tile(9, Qt::green);
        const auto var2 = tile(9, Qt::cyan);
        QImage mvCanvas(220, 90, QImage::Format_ARGB32);
        mvCanvas.fill(Qt::black);
        {
            QPainter mp(&mvCanvas);
            mp.drawImage(20, 25, target); // primary at center (24, 29)
            mp.drawImage(100, 25, var1);  // variant 1 at center (104, 29)
            mp.drawImage(170, 25, var2);  // variant 2 at center (174, 29)
        }
        TargetQuery mq;
        mq.primary.minSimilarity = 0.99;
        mq.variants = {{var1, 0.99}, {var2, 0.99}, {target, 0.99}}; // duplicate primary tests NMS dedup
        mq.countAll = true;
        mq.index = 1;
        const auto m1 = locateTarget(mvCanvas, mvCanvas.rect(), target, {}, mq);
        REQUIRE(m1.match.found && m1.count == 3 && m1.primaryCount == 3);
        REQUIRE(m1.match.center == QPoint(24, 29));

        mq.index = 2;
        const auto m2 = locateTarget(mvCanvas, mvCanvas.rect(), target, {}, mq);
        REQUIRE(m2.match.found && m2.count == 3 && m2.match.center == QPoint(104, 29));

        mq.index = 3;
        const auto m3 = locateTarget(mvCanvas, mvCanvas.rect(), target, {}, mq);
        REQUIRE(m3.match.found && m3.count == 3 && m3.match.center == QPoint(174, 29));

        // Tracking lock selects closest candidate across primary + variants
        mq.index = 1;
        mq.maxJump = 16;
        const auto tracked = locateTarget(mvCanvas, mvCanvas.rect(), target, {}, mq, QPoint(171, 30));
        REQUIRE(tracked.match.found && tracked.match.center == QPoint(174, 29));
    }
}

void rotatingPair() {
    QImage target(18,18,QImage::Format_ARGB32);
    target.fill(Qt::transparent);
    {
        QPainter paint(&target);
        paint.fillRect(2,2,5,14,QColor(237,45,95));
        paint.fillRect(7,3,9,6,QColor(0,218,250));
        paint.fillRect(10,11,4,3,QColor(54,225,98));
    }
    const auto marker=tile(5,Qt::yellow);
    auto scene=[&](int angle,int x,bool marked=true) {
        QImage canvas(180,110,QImage::Format_ARGB32);
        canvas.fill(Qt::black);
        const auto pose=target.transformed(QTransform().rotate(angle),Qt::SmoothTransformation);
        QPainter paint(&canvas);
        paint.drawImage(x-pose.width()/2,50-pose.height()/2,pose);
        paint.drawImage(15,41,target);
        if (marked) paint.drawImage(x-2,28,marker);
        return canvas;
    };
    Script script;
    Action a;
    a.type=ActionType::SearchPicture;
    a.delayMs=0;
    a.params={{"imageId","A"},{"rotation360",true},{"similarity",95},{"onlyMoving",true},
              {"neighborMode","required"},{"neighborImageId","B"},{"neighborRadius",20},
              {"neighborSimilarity",100},{"trackMs",40},{"trackIntervalMs",20},{"maxJump",8},
              {"clickOnFound",true},{"varAngle","angle"},{"onNotFound","stop"}};
    script.actions={a};
    script.embeddedImages={{"A",VisionEngine::encodePng(target)},{"B",VisionEngine::encodePng(marker)}};
    auto screen=std::make_shared<Sequence>();
    auto platform=createDryRunPlatform();
    platform.screen=screen;
    auto input=std::static_pointer_cast<DryRunInputInjector>(platform.input);
    ScriptEngine engine(platform);
    for (bool marked:{true,false}) {
        screen->frames={scene(355,80),scene(359,84),scene(2,87),scene(19,91,marked)};
        screen->i=0;
        const auto res=engine.executeSync(script);
        REQUIRE(res.success==marked);
        if (marked) {
            REQUIRE(res.finalVariables.value("angle")=="19");
            REQUIRE(input->takeLog()==QStringList({"moveMouse(87,50)","moveMouse(91,50)","mouseClick(left)@(91,50)"}));
        } else REQUIRE(input->takeLog()==QStringList({"moveMouse(87,50)"}));
    }
}

void interruptedClick() {
    class Hotkeys final : public IGlobalHotkeyService {
    public:
        std::function<void()> tick;
        void setCallback(HotkeyCallback) override {}
        bool registerHotkey(int,const QString&) override { return true; }
        void unregisterHotkey(int) override {}
        void unregisterAll() override {}
        void poll() override { if (tick) tick(); }
    };
    const auto target=tile(9,Qt::red);
    Script script;
    Action a;
    a.type=ActionType::SearchPicture;
    a.params={{"imageId","A"},{"similarity",100},{"clickOnFound",true},{"onNotFound","stop"}};
    script.actions={a};
    script.embeddedImages={{"A",VisionEngine::encodePng(target)}};
    for (bool pause:{true,false}) {
        auto dry=createDryRunPlatform(target);
        auto input=std::static_pointer_cast<DryRunInputInjector>(dry.input);
        auto keys=std::make_shared<Hotkeys>();
        dry.hotkeys=keys;
        ScriptEngine engine(dry);
        bool acted=false;
        keys->tick=[&]{
            if (acted || input->cursorPos()!=QPoint(4,4)) return;
            acted=true;
            if (pause) {
                engine.setPaused(true);
                engine.setPaused(false);
            } else input->moveMouse(2,2);
        };
        auto res=engine.executeSync(script);
        REQUIRE(acted && !res.success);
        REQUIRE(!input->takeLog().join(",").contains("mouseClick"));
    }
}

void stopChild() {
    QTemporaryDir tmp;
    REQUIRE(tmp.isValid());
    Script child;
    Action step;
    step.type=ActionType::ForLoop;
    step.params={{"start",1},{"end",5000},{"var","i"}};
    Action end;
    end.type=ActionType::EndFor;
    child.actions={step,end};
    auto file=tmp.filePath("child.oamk");
    REQUIRE(ScriptIO::saveToFile(file,child));
    Script parent;
    Action call;
    call.type=ActionType::CallScript;
    call.params={{"path",file}};
    parent.actions={call};
    ScriptEngine engine(createDryRunPlatform());
    QTimer::singleShot(20,&engine,[&]{engine.stop();});
    engine.executeSync(parent);
    REQUIRE(engine.state()==EngineState::Stopped);
}
}

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try { matching(); rotatingPair(); interruptedClick(); stopChild(); }
    catch (const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
    std::cout<<"Target filters, tracking, marker loss, motion, no stale clicks and nested stop passed.\n";
}
