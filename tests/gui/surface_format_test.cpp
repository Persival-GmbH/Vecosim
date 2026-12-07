// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/surface_format.h"

#include <QTest>

namespace vecosim::gui {

class SurfaceFormatTest : public QObject {
    Q_OBJECT

   private slots:

    // Left at the default renderable type, Qt asks the NVIDIA EGL driver for OpenGL ES 4.5, which fails with
    // EGL_BAD_MATCH (issue #28).
    static void RequestsDesktopOpenGl() { QCOMPARE(DefaultSurfaceFormat().renderableType(), QSurfaceFormat::OpenGL); }

    static void RequestsOpenGl45CoreProfile() {
        const QSurfaceFormat format = DefaultSurfaceFormat();
        QCOMPARE(format.majorVersion(), 4);
        QCOMPARE(format.minorVersion(), 5);
        QCOMPARE(format.profile(), QSurfaceFormat::CoreProfile);
    }

    static void RequestsDepthBufferAndMultisampling() {
        const QSurfaceFormat format = DefaultSurfaceFormat();
        QCOMPARE(format.depthBufferSize(), 24);
        QCOMPARE(format.samples(), 4);
    }
};

}  // namespace vecosim::gui

QTEST_APPLESS_MAIN(vecosim::gui::SurfaceFormatTest)
#include "surface_format_test.moc"
