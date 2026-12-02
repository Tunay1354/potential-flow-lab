// test_scene_file.cpp — V2-03: .pflow files. (Presets written back byte for byte and 1.x's messages for damaged files
// are in dev::compareWith1x, test_physics.) Here: save → open is exact (the assignment's verification case 5, also
// with "ç İ" in the file name), numbers are written like Python's repr, what cannot be saved.
#include "dev/compare_1x.h"
#include "model/json.h"
#include "model/scene_file.h"

#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace flowy;

static std::filesystem::path repo() {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(dev::repoDir().c_str())));
}

class TestSceneFile : public QObject {
    Q_OBJECT

private slots:
    void saveAndReopenIsExact() {           // verification case 5
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        for (const auto &entry : std::filesystem::recursive_directory_iterator(repo() / "presets")) {
            if (entry.path().extension() != ".pflow")
                continue;
            const model::SceneDocument a = model::loadScene(entry.path());
            const std::filesystem::path out = std::filesystem::path(dir.path().toStdU16String()) / std::filesystem::path(u8"scene ç İ.pflow");
            model::saveScene(out, a);
            const model::SceneDocument b = model::loadScene(out);
            QVERIFY(a.elements == b.elements);
            QCOMPARE(a.title, b.title);
            QVERIFY(a.view == b.view);
            QVERIFY(a.settings == b.settings);
            QVERIFY(!std::filesystem::exists(out.string() + ".tmp"));
        }
    }

    void pythonFloatRepr() {
        const std::pair<double, const char *> cases[] = {
            {1.0, "1.0"}, {0.0, "0.0"}, {-0.0, "-0.0"}, {0.1, "0.1"}, {1e-05, "1e-05"}, {0.0001, "0.0001"},
            {1e16, "1e+16"}, {1e15, "1000000000000000.0"}, {123456.789, "123456.789"}, {5e-324, "5e-324"},
            {1.7976931348623157e308, "1.7976931348623157e+308"}, {1.2345678901234568e17, "1.2345678901234568e+17"},
            {-2.5, "-2.5"}, {100.0, "100.0"}, {0.30000000000000004, "0.30000000000000004"}, {2.0 / 3.0, "0.6666666666666666"},
        };
        for (auto [x, want] : cases)
            QCOMPARE(QString::fromStdString(json::floatRepr(x)), QString::fromLatin1(want));
    }

    void unsavable() {
        model::SceneDocument doc;
        doc.elements.push_back(physics::Element::make(physics::ElementType::Source));
        doc.elements[0].v[0] = std::numeric_limits<double>::infinity();
        QVERIFY_THROWS_EXCEPTION(model::SceneFileError, model::dumps(doc));
        QVERIFY_THROWS_EXCEPTION(model::SceneFileError, model::loadScene("/no/such/folder/x.pflow"));
    }
};

QTEST_MAIN(TestSceneFile)
#include "test_scene_file.moc"
