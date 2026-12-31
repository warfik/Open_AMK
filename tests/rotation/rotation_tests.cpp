#include "core/Vision.hpp"

#include <QElapsedTimer>
#include <QPainter>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace openamk;

namespace {
QImage icon() {
    QImage image(30,30,QImage::Format_ARGB32);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.fillRect(2,3,7,23,QColor(232,35,39));
    p.fillRect(9,3,17,6,QColor(57,208,99));
    p.fillRect(9,13,9,10,QColor(27,128,196));
    p.fillRect(20,15,7,7,QColor(210,172,46));
    return image;
}

QImage scene(int width, int height) {
    QImage image(width,height,QImage::Format_ARGB32);
    std::mt19937 rng(453);
    for (int y=0;y<height;++y) {
        auto* row=reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x=0;x<width;++x) row[x]=rng()|0xff000000u;
    }
    return image;
}

QRect put(QImage& frame,const QImage& image,QPoint pos,int angle) {
    QImage pose=image.transformed(QTransform().rotate(angle),Qt::SmoothTransformation);
    QPainter p(&frame);
    p.drawImage(pos,pose);
    return {pos,pose.size()};
}

void check(bool value, int line) {
    if (!value) throw std::runtime_error("check failed on line "+std::to_string(line));
}
#define CHECK(expr) check((expr),__LINE__)

void tests() {
    QImage needle=icon();
    TemplateSearchParams options;
    options.minSimilarity=0.95;
    for (int angle=0;angle<360;++angle) {
        QImage canvas=scene(72,72);
        const auto bounds=put(canvas,needle,{16,14},angle);
        options.rotation360=true;
        const auto hit=VisionEngine::findTemplate(canvas,needle,options);
        if (!hit.found || hit.angle!=angle)
            throw std::runtime_error("Missed " + std::to_string(angle) + ", got " + std::to_string(hit.angle));
        CHECK(hit.topLeft==bounds.topLeft() && hit.matchSize==bounds.size());
        CHECK(hit.center==bounds.topLeft()+QPoint(bounds.width()/2,bounds.height()/2));
        options.rotation360=false;
        if (angle==37) CHECK(!VisionEngine::findTemplate(canvas,needle,options).found);
    }
    options.rotation360=true;
    // Templates above the small-image cache limit must still support
    // non-orthogonal angles without allocating all poses at once.
    {
        const auto large = needle.scaled(79,74,Qt::IgnoreAspectRatio,Qt::FastTransformation);
        auto background = scene(154,154);
        const auto bounds = put(background,large,{15,18},217);
        const auto match = VisionEngine::findTemplate(background,large,options);
        CHECK(match.found && match.topLeft==bounds.topLeft() && match.angle==217);
    }
    QImage canvas=scene(292,145);
    put(canvas,needle,{81,16},61);
    put(canvas,needle,{13,25},328);
    put(canvas,needle,{181,80},0);
    const auto all=VisionEngine::findAllTemplates(canvas,needle,options);
    CHECK(all.size()==3);
    CHECK(all[0].angle==328 && all[1].angle==61 && all[2].angle==0);
    options.roi=QRect(75,10,75,66);
    const auto single=VisionEngine::findAllTemplates(canvas,needle,options);
    CHECK(single.size()==1 && single[0].angle==61 && single[0].topLeft==QPoint(81,16));
    options.roi=QRect(175,0,90,76);
    CHECK(!VisionEngine::findTemplate(canvas,needle,options).found);
    options.roi={};
    CHECK(!VisionEngine::findTemplate(canvas,needle,options,[]{return false;}).found);
    QImage keyed(needle.size(),QImage::Format_ARGB32);
    keyed.fill(Qt::magenta);
    QPainter(&keyed).drawImage(0,0,needle);
    options.useAlphaMask=false;
    options.useTransparentColor=true;
    const auto masked=VisionEngine::findAllTemplates(canvas,keyed,options);
    CHECK(masked.size()==3);
    options.useTransparentColor=false;
    CHECK(!VisionEngine::findTemplate(canvas,keyed,options).found);
    options.useAlphaMask=true;
    options.multiScaleHiDpi=true;
    QImage scaled=needle.scaled(45,45,Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    canvas=scene(230,146);
    put(canvas,scaled,{15,11},0);
    put(canvas,scaled,{157,44},133);
    const auto hires=VisionEngine::findAllTemplates(canvas,needle,options);
    CHECK(hires.size()==2 && hires[0].scale==1.5 && hires[1].scale==1.5 && hires[1].angle==133);
    options.rotation360=false;
    const auto upright=VisionEngine::findAllTemplates(canvas,needle,options);
    CHECK(upright.size()==1 && upright[0].scale==1.5 && upright[0].topLeft==QPoint(15,11));
    options.multiScaleHiDpi=false;
    options.rotation360=true;
    for (int angle:{17,23,37,44,74,105,279,332}) {
        canvas=scene(130,130);
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        painter.translate(76,44);
        painter.rotate(angle);
        painter.drawImage(-15,-15,needle);
        painter.end();
        const auto m=VisionEngine::findTemplate(canvas,needle,options);
        CHECK(m.found && std::abs(m.angle-angle)<=2 && (m.center-QPoint(76,44)).manhattanLength()<=2);
    }

    // Circular mask: opaque rectangular crop with noisy corners (typical game screen snip)
    // must still match when rotated onto a completely different background!
    QImage roundCrop(30, 30, QImage::Format_ARGB32);
    roundCrop.fill(QColor(15, 25, 45)); // old dark background in corners
    {
        QPainter p(&roundCrop);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(40, 140, 230));
        p.drawEllipse(3, 3, 24, 24);
        p.fillRect(11, 5, 8, 9, QColor(245, 200, 35)); // directional crest
        p.fillRect(7, 15, 16, 6, QColor(220, 45, 65));
    }
    QImage spriteOnly = VisionEngine::applyCircularMask(roundCrop);
    for (int angle : {0, 33, 97, 164, 241, 319}) {
        QImage gameBg(110, 110, QImage::Format_ARGB32);
        gameBg.fill(QColor(210, 235, 255)); // totally different bright ice background
        QPainter gp(&gameBg);
        gp.setRenderHint(QPainter::SmoothPixmapTransform);
        gp.translate(58, 52);
        gp.rotate(angle);
        gp.drawImage(-15, -15, spriteOnly);
        gp.end();

        TemplateSearchParams pNoMask;
        pNoMask.rotation360 = true;
        pNoMask.circularMask = false;
        pNoMask.minSimilarity = 0.90;
        CHECK(!VisionEngine::findTemplate(gameBg, roundCrop, pNoMask).found);

        TemplateSearchParams pMask = pNoMask;
        pMask.circularMask = true;
        const auto hit = VisionEngine::findTemplate(gameBg, roundCrop, pMask);
        int angDiff = std::abs(hit.angle - angle);
        angDiff = std::min(angDiff, 360 - angDiff);
        if (!(hit.found && angDiff <= 3 && (hit.center - QPoint(58, 52)).manhattanLength() <= 2)) {
            throw std::runtime_error("circularMask failed at angle=" + std::to_string(angle) +
                " found=" + std::to_string(hit.found) + " gotAngle=" + std::to_string(hit.angle) +
                " sim=" + std::to_string(hit.similarity) + " cx=" + std::to_string(hit.center.x()) +
                " cy=" + std::to_string(hit.center.y()));
        }
    }

    // Wave 2 (M-18): Anti-aliased rotated template match + legacyPixelMatch rotated match
    {
        QImage aaCanvas = scene(130, 130);
        {
            QPainter ap(&aaCanvas);
            ap.setRenderHint(QPainter::Antialiasing, true);
            ap.setRenderHint(QPainter::SmoothPixmapTransform, true);
            ap.translate(64.4, 62.6);
            ap.rotate(53);
            ap.drawImage(-15, -15, needle);
        }
        TemplateSearchParams aaOpts;
        aaOpts.rotation360 = true;
        aaOpts.minSimilarity = 0.88;
        const auto aaHit = VisionEngine::findTemplate(aaCanvas, needle, aaOpts);
        int aaDiff = std::abs(aaHit.angle - 53);
        aaDiff = std::min(aaDiff, 360 - aaDiff);
        CHECK(aaHit.found && aaDiff <= 3 && (aaHit.center - QPoint(64, 63)).manhattanLength() <= 2);

        TemplateSearchParams legOpts;
        legOpts.rotation360 = true;
        legOpts.legacyPixelMatch = true;
        legOpts.minSimilarity = 0.85;
        const auto legHit = VisionEngine::findTemplate(aaCanvas, needle, legOpts);
        int legDiff = std::abs(legHit.angle - 53);
        legDiff = std::min(legDiff, 360 - legDiff);
        CHECK(legHit.found && legDiff <= 3 && (legHit.center - QPoint(64, 63)).manhattanLength() <= 2);
    }
}

void checkRectangles() {
    // Include a sub-vector width, full vectors, a scalar tail and >128-pixel
    // rows. Place the only hit at the very last legal origin in the ROI.
    for (QSize size:{QSize(3,87),QSize(16,16),QSize(110,11),QSize(259,7)}) {
        QImage needle=scene(size.width(),size.height());
        QImage canvas=scene(size.width()+44,size.height()+32);
        const QPoint pos(41,29);
        const auto perturb=[](int c){ return c<128 ? c+51 : c-51; };
        for (int y=0;y<size.height();++y) {
            for (int x=0;x<size.width();++x) {
                const auto c=needle.pixel(x,y);
                canvas.setPixel(pos+QPoint(x,y),qRgba(perturb(qRed(c)),perturb(qGreen(c)),perturb(qBlue(c)),17));
            }
        }
        TemplateSearchParams options;
        options.roi=QRect(QPoint(2,1),pos+QPoint(size.width()-1,size.height()-1));
        // All RGB differences are exactly 51. Alpha is not scored.
        options.minSimilarity=.8;
        const auto hits=VisionEngine::findAllTemplates(canvas,needle,options);
        CHECK(hits.size()==1 && hits[0].topLeft==pos && hits[0].similarity==.8);
        const auto single=VisionEngine::findTemplate(canvas,needle,options);
        CHECK(single.found && single.topLeft==pos && single.similarity==.8);
        options.minSimilarity=.800001;
        CHECK(VisionEngine::findAllTemplates(canvas,needle,options).isEmpty());
        CHECK(!VisionEngine::findTemplate(canvas,needle,options).found);
        // One transparent pixel switches to the sparse-mask path.
        needle.setPixel(0,0,qRgba(255,255,255,0));
        canvas.setPixel(pos,qRgb(0,0,0));
        options.minSimilarity=.8;
        const auto masked=VisionEngine::findAllTemplates(canvas,needle,options);
        CHECK(masked.size()==1 && masked[0].topLeft==pos && masked[0].similarity==.8);
    }
}

void benchmark() {
    auto needle=icon();
    QImage canvas=scene(776,504);
    put(canvas,needle,{372,243},317);
    TemplateSearchParams options;
    options.rotation360=true;
    options.minSimilarity=0.95;
    for (auto r:{canvas.rect(),QRect(320,190,130,130)}) {
        options.roi=r;
        QElapsedTimer clock;
        clock.start();
        for (int i=0;i<5;++i) {
            const auto hits=VisionEngine::findAllTemplates(canvas,needle,options);
            CHECK(hits.size()==1 && hits[0].angle==317);
        }
        std::cout << "360 degrees, 30x30 in " << r.width() << 'x' << r.height()
                  << ", mean of 5 frames: " << clock.elapsed()/5.0 << " ms\n";
    }
    options={};
    options.minSimilarity=.8;
    const auto rectangle=canvas.copy(233,148,110,11);
    QElapsedTimer clock;
    clock.start();
    for (int i=0;i<5;++i) {
        const auto hits=VisionEngine::findAllTemplates(canvas,rectangle,options);
        CHECK(hits.size()==1 && hits[0].topLeft==QPoint(233,148));
    }
    std::cout << "110x11 in 776x504, mean of 5 frames: " << clock.elapsed()/5.0 << " ms\n";
}
}

int main() {
    try { tests(); checkRectangles(); benchmark(); }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
}
