#pragma once

#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantList>
#include <QVector3D>

#include <atomic>
#include <functional>
#include <memory>

class QQuick3DGeometry;
#include <QtQuick3D/QQuick3DObject>
class QQuick3DTextureData;
class QThreadPool;
struct ModelData;

// Reads a glTF or GLB model off the UI thread and hands its parts to Qt
// Quick 3D: one geometry, colour and texture per primitive, already placed
// where the scene's nodes put them. A new source cancels the read under
// way, and what an older read brings back is dropped, so stepping quickly
// through models only ever builds the one the cursor rests on.
class ModelLoader : public QObject {
    Q_OBJECT
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    // The scene node the parts' geometry and textures belong to: Qt Quick
    // 3D only draws what is part of a scene.
    Q_PROPERTY(QQuick3DObject *holder READ holder WRITE setHolder NOTIFY holderChanged)
    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString errorString READ errorString NOTIFY statusChanged)
    // How far the read has come, 0 to 1, while loading.
    Q_PROPERTY(qreal progress READ progress NOTIFY progressChanged)
    // Each part: geometry, color, texture (or null), metalness, roughness.
    Q_PROPERTY(QVariantList parts READ parts NOTIFY partsChanged)
    // The model's extent in the scene, once it's in.
    Q_PROPERTY(QVector3D minimum READ minimum NOTIFY partsChanged)
    Q_PROPERTY(QVector3D maximum READ maximum NOTIFY partsChanged)
    // What the file says about itself (generator, copyright, extras) and
    // what's in it (vertices, triangles, materials…), as label → text.
    Q_PROPERTY(QVariantList info READ info NOTIFY partsChanged)

public:
    enum Status { Empty, Loading, Ready, Error };
    Q_ENUM(Status)

    explicit ModelLoader(QObject *parent = nullptr);
    ~ModelLoader() override;

    QUrl source() const { return m_source; }
    QQuick3DObject *holder() const { return m_holder; }
    void setHolder(QQuick3DObject *holder);
    void setSource(const QUrl &source);
    Status status() const { return m_status; }
    QString errorString() const { return m_error; }
    QVariantList parts() const { return m_parts; }
    QVector3D minimum() const { return m_minimum; }
    QVector3D maximum() const { return m_maximum; }
    qreal progress() const { return m_progress; }
    QVariantList info() const { return m_info; }

    // The whole read, as the worker does it: public for the tests.
    static std::shared_ptr<ModelData> read(const QString &path, const std::atomic<bool> &cancelled,
                                           const std::function<void(qreal)> &progress = {});

signals:
    void sourceChanged();
    void holderChanged();
    void statusChanged();
    void partsChanged();
    void progressChanged();

private:
    void clear();
    void receive(quint64 generation, std::shared_ptr<ModelData> data);
    void setStatus(Status status, const QString &error = QString());

    QUrl m_source;
    QPointer<QQuick3DObject> m_holder;
    Status m_status = Empty;
    QString m_error;
    QVariantList m_parts;
    QList<QObject *> m_owned;
    QVector3D m_minimum;
    QVector3D m_maximum;
    qreal m_progress = 0;
    QVariantList m_info;
    void setProgress(qreal progress);
    quint64 m_generation = 0;
    std::shared_ptr<std::atomic<bool>> m_cancel;
};
