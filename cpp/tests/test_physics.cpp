// test_physics.cpp — V2-03: the C++ elements, superposition and scene check against 1.x. The comparison itself is
// dev::compareWith1x (also Help → Compare with 1.x in the program): every value at 3408 sample points, the fluid
// region, |V∞|, singular points, the element summaries, the scene check's messages, the scene files.
#include "dev/compare_1x.h"
#include "physics/field.h"
#include "physics/validation.h"

#include <QtTest>

#include <cmath>

using namespace flowy;
using namespace flowy::physics;

class TestPhysics : public QObject {
    Q_OBJECT
private slots:
    void everythingMatches1x() {
        const dev::Report r = dev::compareWith1x();
        qInfo("\n%s", r.text().c_str());
        QVERIFY2(r.ok(), r.text().c_str());
        int checked = 0;
        for (const auto &p : r.parts)
            checked += p.checked;
        QVERIFY(checked > 7000);
    }

    void elementTable() {
        QCOMPARE(int(allTypes().size()), 6);
        for (const auto &t : allTypes()) {
            QCOMPARE(typeByKey(t.key), &t);
            QVERIFY(int(t.params.size()) <= MAX_PARAMS);
        }
        QCOMPARE(typeByKey("magnet"), nullptr);
        Element s = Element::make(ElementType::Source);
        s.set("m", -2.0);
        QCOMPARE(s.get("m"), -2.0);
        QVERIFY_THROWS_EXCEPTION(std::out_of_range, s.get("Gamma"));
    }

    void cylinderOnTheSurface() {
        // uniform V∞ = 1 + doublet μ = 1: a cylinder of radius 1, V = 2 sin θ on it, Cp = 1 − 4 sin²θ, ψ = 0
        Scene s = {Element::make(ElementType::Uniform), Element::make(ElementType::Doublet)};
        for (double th : {0.3, 1.2, 2.0, -0.7}) {
            const cplx z = std::polar(1.0, th);
            const cplx w = complexVelocity(s, z);
            QVERIFY(std::abs(std::abs(w) - 2 * std::abs(std::sin(th))) < 1e-14);
            QVERIFY(std::abs(pressureCoefficient(w, *referenceSpeed(s)) - (1 - 4 * std::sin(th) * std::sin(th)))
                    < 1e-13);
            QVERIFY(std::abs(complexPotential(s, z).imag()) < 1e-14);
        }
    }

    void wallScenesAskForImages() {
        Scene s = {Element::make(ElementType::Source), Element::make(ElementType::Wall)};
        QVERIFY(imagesNeeded(s));                 // the method of images comes in V2-06
        s[1].enabled = false;
        QVERIFY(!imagesNeeded(s));
        Scene sector = {Element::make(ElementType::Sector)};
        QVERIFY(!imagesNeeded(sector));
        sector.push_back(Element::make(ElementType::Source));
        QVERIFY(imagesNeeded(sector));
    }
};

QTEST_MAIN(TestPhysics)
#include "test_physics.moc"
