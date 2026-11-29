#include "iconprovider.h"
#include "sessiontheme.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QImage>
#include <QFile>
#include <cstdio>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(int argc,char** argv) {
 QTemporaryDir temp; CHECK(temp.isValid());
 qputenv("XDG_DATA_HOME",temp.path().toUtf8());
 qputenv("XDG_DATA_DIRS",temp.path().toUtf8());
 QApplication app(argc,argv);
 CHECK(QDir().mkpath(temp.path()+"/pixmaps"));
 QImage image(48,48,QImage::Format_ARGB32); image.fill(QColor("#61aa55"));
 const auto path=temp.path()+"/pixmaps/essora-rox-test.png"; CHECK(image.save(path));
 RoxSessionTheme::configureIcons();
 RoxIconProvider provider;
 const auto desktop=temp.path()+"/test.desktop";
 auto check=[&](const QString& icon) {
  QFile f(desktop); if (!f.open(QIODevice::WriteOnly|QIODevice::Truncate)) return false;
  f.write((QStringLiteral("[Desktop Entry]\nType=Application\nName=Test\nIcon=")+icon+QStringLiteral("\n[Desktop Action Other]\nIcon=missing\n")).toUtf8()); f.close();
  const auto pixmap=provider.icon(QFileInfo(desktop)).pixmap(48,48);
  return !pixmap.isNull() && pixmap.toImage().pixelColor(24,24)==QColor("#61aa55");
 };
 CHECK(check(QStringLiteral("essora-rox-test"))); CHECK(check(path));
 CHECK(check(QStringLiteral("essora-rox-test.png")));
 return 0;
}
