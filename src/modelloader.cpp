#include "modelloader.h"

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QScopeGuard>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QJsonObject>
#include <QLocale>
#include <QMatrix3x3>
#include <QMatrix4x4>
#include <QPointer>
#include <QQmlEngine>
#include <QThreadPool>
#include <QVector4D>
#include <QtConcurrent/QtConcurrentRun>
#include <QtQuick3D/QQuick3DGeometry>
#include <QtQuick3D/QQuick3DTextureData>

#include <cmath>
#include <cstring>
#include <limits>

#define CGLTF_IMPLEMENTATION
#include "third_party/cgltf.h"

// What a read brings back: plain data, made into Qt Quick 3D objects on the
// UI thread.
struct ModelData {
    struct Part {
        QByteArray vertices; // position, normal, uv: 8 floats a vertex
        QByteArray indices;  // quint32
        QVector3D minimum;
        QVector3D maximum;
        QVector4D color{1, 1, 1, 1};
        float metalness = 0;
        float roughness = 0.8f;
        int image = -1;
    };
    QList<Part> parts;
    QList<QImage> images;
    QString error;
    QList<QPair<QString, QString>> info;
    QVector3D minimum;
    QVector3D maximum;
};

namespace {

constexpr int floatsPerVertex = 8;
constexpr int maxTexture = 2048;

QThreadPool *pool() {
    static QThreadPool *threads = [] {
        auto *p = new QThreadPool;
        p->setMaxThreadCount(2);
        return p;
    }();
    return threads;
}

const cgltf_accessor *attribute(const cgltf_primitive &primitive, cgltf_attribute_type type, int index = 0) {
    for (cgltf_size i = 0; i < primitive.attributes_count; ++i)
        if (primitive.attributes[i].type == type && primitive.attributes[i].index == index)
            return primitive.attributes[i].data;
    return nullptr;
}

QImage decodeImage(const cgltf_image &image, const QString &modelPath) {
    QImage decoded;
    if (image.buffer_view && image.buffer_view->buffer && image.buffer_view->buffer->data) {
        const auto *bytes = static_cast<const uchar *>(image.buffer_view->buffer->data) + image.buffer_view->offset;
        decoded.loadFromData(bytes, int(image.buffer_view->size));
    } else if (image.uri) {
        const QByteArray uri(image.uri);
        if (uri.startsWith("data:")) {
            const qsizetype comma = uri.indexOf(',');
            if (comma > 0)
                decoded.loadFromData(QByteArray::fromBase64(uri.mid(comma + 1)));
        } else {
            QByteArray relative = uri;
            cgltf_decode_uri(relative.data());
            relative.truncate(qstrlen(relative.constData()));
            decoded.load(QFileInfo(modelPath).dir().filePath(QString::fromUtf8(relative)));
        }
    }
    if (decoded.isNull())
        return decoded;
    if (decoded.width() > maxTexture || decoded.height() > maxTexture)
        decoded = decoded.scaled(maxTexture, maxTexture, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    return decoded.convertToFormat(QImage::Format_RGBA8888);
}

bool needsUnsupportedExtension(const cgltf_data *data, QString *which) {
    for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
        const QByteArray name(data->extensions_required[i]);
        if (name == "KHR_draco_mesh_compression" || name == "EXT_meshopt_compression" || name == "KHR_mesh_quantization") {
            *which = QString::fromLatin1(name);
            return true;
        }
    }
    return false;
}

} // namespace

std::shared_ptr<ModelData> ModelLoader::read(const QString &path, const std::atomic<bool> &cancelled,
                                             const std::function<void(qreal)> &progress) {
    auto result = std::make_shared<ModelData>();
    // Reading the file is the first fifth, the vertices most of the rest,
    // the textures the last tenth.
    const auto report = [&progress](qreal done) { if (progress) progress(done); };
    const QByteArray file = QFile::encodeName(path);
    cgltf_options options{};
    cgltf_data *data = nullptr;
    if (cgltf_parse_file(&options, file.constData(), &data) != cgltf_result_success) {
        result->error = QStringLiteral("Not a readable glTF file.");
        return result;
    }
    const auto done = qScopeGuard([data] { cgltf_free(data); });
    QString extension;
    if (needsUnsupportedExtension(data, &extension)) {
        result->error = QStringLiteral("Compressed models (%1) aren't supported.").arg(extension);
        return result;
    }
    if (cgltf_load_buffers(&options, data, file.constData()) != cgltf_result_success) {
        result->error = QStringLiteral("The model's data couldn't be read.");
        return result;
    }

    report(0.2);
    cgltf_size totalVertices = 0;
    for (cgltf_size n = 0; n < data->nodes_count; ++n)
        if (const cgltf_mesh *mesh = data->nodes[n].mesh)
            for (cgltf_size p = 0; p < mesh->primitives_count; ++p)
                if (const cgltf_accessor *positions = attribute(mesh->primitives[p], cgltf_attribute_type_position))
                    totalVertices += positions->count;
    cgltf_size verticesDone = 0;

    QHash<const cgltf_image *, int> imageIndex;
    QList<const cgltf_image *> wanted;
    constexpr float inf = std::numeric_limits<float>::infinity();
    QVector3D low(inf, inf, inf);
    QVector3D high(-inf, -inf, -inf);

    for (cgltf_size n = 0; n < data->nodes_count; ++n) {
        const cgltf_node &node = data->nodes[n];
        if (!node.mesh)
            continue;
        float m[16];
        cgltf_node_transform_world(&node, m);
        const QMatrix4x4 world = QMatrix4x4(m).transposed();
        const QMatrix3x3 normals = world.normalMatrix();

        for (cgltf_size p = 0; p < node.mesh->primitives_count; ++p) {
            if (cancelled.load())
                return nullptr;
            const cgltf_primitive &primitive = node.mesh->primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles)
                continue;
            const cgltf_accessor *positions = attribute(primitive, cgltf_attribute_type_position);
            if (!positions || positions->count == 0)
                continue;
            const cgltf_accessor *normalData = attribute(primitive, cgltf_attribute_type_normal);
            const cgltf_accessor *uvData = attribute(primitive, cgltf_attribute_type_texcoord);
            const cgltf_size count = positions->count;

            ModelData::Part part;
            part.vertices.resize(qsizetype(count * floatsPerVertex * sizeof(float)));
            auto *v = reinterpret_cast<float *>(part.vertices.data());
            QVector3D partLow(inf, inf, inf);
            QVector3D partHigh(-inf, -inf, -inf);
            for (cgltf_size i = 0; i < count; ++i) {
                if ((i & 0xffff) == 0) {
                    if (cancelled.load())
                        return nullptr;
                    report(0.2 + 0.7 * qreal(verticesDone + i) / qreal(std::max<cgltf_size>(totalVertices, 1)));
                }
                float in[4] = {0, 0, 0, 0};
                float *out = v + i * floatsPerVertex;
                cgltf_accessor_read_float(positions, i, in, 3);
                const QVector3D at = world.map(QVector3D(in[0], in[1], in[2]));
                out[0] = at.x(); out[1] = at.y(); out[2] = at.z();
                partLow = QVector3D(std::min(partLow.x(), at.x()), std::min(partLow.y(), at.y()), std::min(partLow.z(), at.z()));
                partHigh = QVector3D(std::max(partHigh.x(), at.x()), std::max(partHigh.y(), at.y()), std::max(partHigh.z(), at.z()));
                if (normalData && i < normalData->count) {
                    float nIn[3] = {0, 0, 1};
                    cgltf_accessor_read_float(normalData, i, nIn, 3);
                    const QVector3D turned = QVector3D(
                        normals(0, 0) * nIn[0] + normals(0, 1) * nIn[1] + normals(0, 2) * nIn[2],
                        normals(1, 0) * nIn[0] + normals(1, 1) * nIn[1] + normals(1, 2) * nIn[2],
                        normals(2, 0) * nIn[0] + normals(2, 1) * nIn[1] + normals(2, 2) * nIn[2]).normalized();
                    out[3] = turned.x(); out[4] = turned.y(); out[5] = turned.z();
                } else {
                    out[3] = out[4] = out[5] = 0;
                }
                if (uvData && i < uvData->count) {
                    float uv[2] = {0, 0};
                    cgltf_accessor_read_float(uvData, i, uv, 2);
                    out[6] = uv[0]; out[7] = uv[1];
                } else {
                    out[6] = out[7] = 0;
                }
            }

            const cgltf_size indexCount = primitive.indices ? primitive.indices->count : count;
            part.indices.resize(qsizetype(indexCount * sizeof(quint32)));
            auto *idx = reinterpret_cast<quint32 *>(part.indices.data());
            for (cgltf_size i = 0; i < indexCount; ++i)
                idx[i] = primitive.indices ? quint32(cgltf_accessor_read_index(primitive.indices, i)) : quint32(i);

            // Without normals of its own, each vertex gets the average of
            // its triangles' faces.
            if (!normalData) {
                for (cgltf_size t = 0; t + 2 < indexCount; t += 3) {
                    const quint32 a = idx[t], b = idx[t + 1], c = idx[t + 2];
                    if (a >= count || b >= count || c >= count)
                        continue;
                    const QVector3D pa(v[a * 8], v[a * 8 + 1], v[a * 8 + 2]);
                    const QVector3D pb(v[b * 8], v[b * 8 + 1], v[b * 8 + 2]);
                    const QVector3D pc(v[c * 8], v[c * 8 + 1], v[c * 8 + 2]);
                    const QVector3D face = QVector3D::crossProduct(pb - pa, pc - pa);
                    for (const quint32 k : {a, b, c}) {
                        v[k * 8 + 3] += face.x(); v[k * 8 + 4] += face.y(); v[k * 8 + 5] += face.z();
                    }
                }
                for (cgltf_size i = 0; i < count; ++i) {
                    float *nrm = v + i * floatsPerVertex + 3;
                    const QVector3D sum = QVector3D(nrm[0], nrm[1], nrm[2]).normalized();
                    nrm[0] = sum.x(); nrm[1] = sum.y(); nrm[2] = sum.z();
                }
            }

            if (const cgltf_material *material = primitive.material; material && material->has_pbr_metallic_roughness) {
                const auto &pbr = material->pbr_metallic_roughness;
                part.color = QVector4D(pbr.base_color_factor[0], pbr.base_color_factor[1], pbr.base_color_factor[2], pbr.base_color_factor[3]);
                part.metalness = pbr.metallic_factor;
                part.roughness = pbr.roughness_factor;
                if (pbr.base_color_texture.texture && pbr.base_color_texture.texture->image) {
                    const cgltf_image *image = pbr.base_color_texture.texture->image;
                    if (!imageIndex.contains(image)) {
                        imageIndex.insert(image, int(wanted.size()));
                        wanted.append(image);
                    }
                    part.image = imageIndex.value(image);
                }
            }
            part.minimum = partLow;
            part.maximum = partHigh;
            low = QVector3D(std::min(low.x(), partLow.x()), std::min(low.y(), partLow.y()), std::min(low.z(), partLow.z()));
            high = QVector3D(std::max(high.x(), partHigh.x()), std::max(high.y(), partHigh.y()), std::max(high.z(), partHigh.z()));
            result->parts.append(std::move(part));
            verticesDone += count;
        }
    }

    for (const cgltf_image *image : std::as_const(wanted)) {
        if (cancelled.load())
            return nullptr;
        report(0.9 + 0.1 * qreal(result->images.size()) / qreal(wanted.size()));
        result->images.append(decodeImage(*image, path));
    }
    report(1.0);
    // What the file says about itself, then what's in it.
    const auto add = [&result](const QString &label, const QString &text) {
        if (!text.trimmed().isEmpty())
            result->info.append({label, text.trimmed()});
    };
    add(QStringLiteral("Made with"), QString::fromUtf8(data->asset.generator ? data->asset.generator : ""));
    add(QStringLiteral("Copyright"), QString::fromUtf8(data->asset.copyright ? data->asset.copyright : ""));
    add(QStringLiteral("glTF"), QString::fromUtf8(data->asset.version ? data->asset.version : ""));
    // The file's own notes ("extras"), one row per value: a nested object
    // such as a "source" block gives its fields as rows of their own, a list
    // of words is joined, and a note already shown isn't shown twice.
    QSet<QString> seen;
    const auto scalar = [](const QJsonValue &value) -> QString {
        return value.isString() ? value.toString()
             : value.isDouble() ? QString::number(value.toDouble())
             : value.isBool() ? (value.toBool() ? QStringLiteral("yes") : QStringLiteral("no"))
             : QString();
    };
    const auto note = [&](const QString &key, const QJsonValue &value) {
        QString text;
        if (value.isArray()) {
            QStringList words;
            for (const QJsonValue &item : value.toArray())
                words.append(item.isObject() || item.isArray()
                    ? QString::fromUtf8(QJsonDocument::fromVariant(item.toVariant()).toJson(QJsonDocument::Compact))
                    : scalar(item));
            text = words.join(QStringLiteral(", "));
        } else if (value.isObject()) {
            text = QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        } else {
            text = scalar(value);
        }
        if (text.size() > 300)
            text = text.left(300) + QStringLiteral("…");
        const QString both = key + QChar(0) + text;
        if (seen.contains(both))
            return;
        seen.insert(both);
        add(key, text);
    };
    const auto extras = [&](const cgltf_extras &extra) {
        if (!extra.data)
            return;
        const QJsonObject object = QJsonDocument::fromJson(QByteArray(extra.data)).object();
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (it.value().isObject()) {
                const QJsonObject inner = it.value().toObject();
                for (auto at = inner.begin(); at != inner.end(); ++at)
                    note(at.key(), at.value());
            } else {
                note(it.key(), it.value());
            }
        }
    };
    extras(data->asset.extras);
    if (data->scene)
        extras(data->scene->extras);
    QStringList used;
    for (cgltf_size i = 0; i < data->extensions_used_count; ++i)
        used.append(QString::fromUtf8(data->extensions_used[i]));
    add(QStringLiteral("Extensions"), used.join(QStringLiteral(", ")));
    cgltf_size triangles = 0;
    for (const ModelData::Part &part : std::as_const(result->parts))
        triangles += cgltf_size(part.indices.size() / qsizetype(sizeof(quint32)) / 3);
    const QLocale locale;
    add(QStringLiteral("Vertices"), locale.toString(qulonglong(verticesDone)));
    add(QStringLiteral("Triangles"), locale.toString(qulonglong(triangles)));
    add(QStringLiteral("Meshes"), locale.toString(qulonglong(data->meshes_count)));
    if (data->materials_count)
        add(QStringLiteral("Materials"), locale.toString(qulonglong(data->materials_count)));
    if (data->images_count)
        add(QStringLiteral("Textures"), locale.toString(qulonglong(data->images_count)));
    if (data->animations_count)
        add(QStringLiteral("Animations"), locale.toString(qulonglong(data->animations_count)));
    if (data->skins_count)
        add(QStringLiteral("Skins"), locale.toString(qulonglong(data->skins_count)));

    if (result->parts.isEmpty()) {
        result->error = QStringLiteral("The model has no triangles to show.");
        return result;
    }
    result->minimum = low;
    result->maximum = high;
    return result;
}

ModelLoader::ModelLoader(QObject *parent) : QObject(parent) {}

void ModelLoader::setHolder(QQuick3DObject *holder) {
    if (holder == m_holder)
        return;
    m_holder = holder;
    emit holderChanged();
}

ModelLoader::~ModelLoader() {
    if (m_cancel)
        m_cancel->store(true);
    for (QObject *object : std::as_const(m_owned))
        object->deleteLater();
}

void ModelLoader::setSource(const QUrl &source) {
    if (source == m_source)
        return;
    m_source = source;
    emit sourceChanged();
    // Whatever is being read for the last source is of no use now.
    if (m_cancel)
        m_cancel->store(true);
    ++m_generation;
    clear();
    if (!source.isLocalFile()) {
        setStatus(Empty);
        return;
    }
    setStatus(Loading);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    m_cancel = cancel;
    const quint64 generation = m_generation;
    const QString path = source.toLocalFile();
    QPointer<ModelLoader> self(this);
    setProgress(0);
    pool()->start([self, cancel, generation, path] {
        // Progress goes to the UI thread in steps of a few percent.
        auto last = std::make_shared<qreal>(-1);
        const auto progress = [self, cancel, generation, last](qreal done) {
            if (cancel->load() || (done < 1.0 && done - *last < 0.03))
                return;
            *last = done;
            QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, done] {
                if (self && self->m_generation == generation)
                    self->setProgress(done);
            }, Qt::QueuedConnection);
        };
        std::shared_ptr<ModelData> data = read(path, *cancel, progress);
        if (!data || cancel->load())
            return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, data] {
            if (self)
                self->receive(generation, data);
        }, Qt::QueuedConnection);
    });
}

void ModelLoader::clear() {
    const bool had = !m_parts.isEmpty();
    m_parts.clear();
    for (QObject *object : std::as_const(m_owned))
        object->deleteLater();
    m_owned.clear();
    m_minimum = m_maximum = QVector3D();
    m_info.clear();
    if (had)
        emit partsChanged();
}

void ModelLoader::setProgress(qreal progress) {
    if (qFuzzyCompare(progress, m_progress))
        return;
    m_progress = progress;
    emit progressChanged();
}

void ModelLoader::setStatus(Status status, const QString &error) {
    if (status == m_status && error == m_error)
        return;
    m_status = status;
    m_error = error;
    emit statusChanged();
}

void ModelLoader::receive(quint64 generation, std::shared_ptr<ModelData> data) {
    if (generation != m_generation)
        return;
    if (!data->error.isEmpty()) {
        setStatus(Error, data->error);
        return;
    }
    QList<QQuick3DTextureData *> textures;
    for (const QImage &image : std::as_const(data->images)) {
        if (image.isNull()) {
            textures.append(nullptr);
            continue;
        }
        auto *texture = new QQuick3DTextureData(m_holder);
        texture->setSize(image.size());
        texture->setFormat(QQuick3DTextureData::RGBA8);
        texture->setHasTransparency(image.hasAlphaChannel());
        texture->setTextureData(QByteArray(reinterpret_cast<const char *>(image.constBits()), image.sizeInBytes()));
        texture->update();
        textures.append(texture);
        QQmlEngine::setObjectOwnership(texture, QQmlEngine::CppOwnership);
        m_owned.append(texture);
    }
    for (const ModelData::Part &part : std::as_const(data->parts)) {
        auto *geometry = new QQuick3DGeometry(m_holder);
        geometry->setStride(int(floatsPerVertex * sizeof(float)));
        geometry->setPrimitiveType(QQuick3DGeometry::PrimitiveType::Triangles);
        geometry->addAttribute(QQuick3DGeometry::Attribute::PositionSemantic, 0, QQuick3DGeometry::Attribute::F32Type);
        geometry->addAttribute(QQuick3DGeometry::Attribute::NormalSemantic, 3 * sizeof(float), QQuick3DGeometry::Attribute::F32Type);
        geometry->addAttribute(QQuick3DGeometry::Attribute::TexCoord0Semantic, 6 * sizeof(float), QQuick3DGeometry::Attribute::F32Type);
        geometry->addAttribute(QQuick3DGeometry::Attribute::IndexSemantic, 0, QQuick3DGeometry::Attribute::U32Type);
        geometry->setVertexData(part.vertices);
        geometry->setIndexData(part.indices);
        geometry->setBounds(part.minimum, part.maximum);
        geometry->update();
        QQmlEngine::setObjectOwnership(geometry, QQmlEngine::CppOwnership);
        m_owned.append(geometry);
        QQuick3DTextureData *texture = part.image >= 0 && part.image < textures.size() ? textures.at(part.image) : nullptr;
        m_parts.append(QVariantMap{
            {"geometry", QVariant::fromValue(geometry)},
            {"color", QColor::fromRgbF(part.color.x(), part.color.y(), part.color.z(), part.color.w())},
            {"texture", QVariant::fromValue(texture)},
            {"metalness", part.metalness},
            {"roughness", part.roughness},
        });
    }
    m_minimum = data->minimum;
    m_maximum = data->maximum;
    m_info.clear();
    for (const auto &[label, text] : std::as_const(data->info))
        m_info.append(QVariantMap{{"label", label}, {"text", text}});
    emit partsChanged();
    setStatus(Ready);
}
