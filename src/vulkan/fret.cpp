// Open Fret T5 parallel rescoring. The encoder sees the whole window. Each
// causal decoder row conditions on MT's draft TAB prefix, not future TAB.
#include <QtCore>
#include <cmath>
#include <ggml-cpp.h>
#include <ggml-cpu.h>
#include <ggml-vulkan.h>
#include <iostream>
#include <map>

using Tensor = ggml_tensor *;
using Floats = std::vector<float>;
static QByteArray asset(QString name, QByteArray hash)
{
    QFile file(QCoreApplication::applicationDirPath() + "/open-fret/" + name);
    if (!file.open(QIODevice::ReadOnly))
        throw std::runtime_error("Missing Open Fret files");
    auto bytes = file.readAll();
    if (QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != hash)
        throw std::runtime_error("Unexpected Open Fret checkpoint");
    return bytes;
}
struct Model
{
    ggml_backend_ptr backend;
    ggml_context_ptr weights{ggml_init({1024 * 1024, nullptr, true})};
    ggml_backend_buffer_ptr storage;
    std::map<QString, Tensor> tensors;
    std::map<QString, const float *> host;
    QByteArray data;
    QJsonObject vocab;
    QString device;
    Model(bool cpu)
    {
        if (!cpu && ggml_backend_vk_get_device_count() > 0)
        {
            backend.reset(ggml_backend_vk_init(0));
            char desc[256] = {};
            ggml_backend_vk_get_device_description(0, desc, sizeof(desc));
            device = "Vulkan0 " + QString::fromUtf8(desc);
        }
        if (!backend)
        {
            backend.reset(ggml_backend_cpu_init());
            ggml_backend_cpu_set_n_threads(backend.get(), qBound(1, QThread::idealThreadCount() / 2, 6));
            device = "CPU";
        }
        vocab = QJsonDocument::fromJson(asset(
            "tokenizer.json", "519b5ef56e2828f3a1c6f51c41080483bda344ba0b3df39fbd294f9b09808097"))["model"]["vocab"]
                    .toObject();
        data = asset("model.safetensors", "6fbe0fef2a215e71621796d7c0f7a3617c4395432e8efb6483028269569d7e11");
        auto len = qFromLittleEndian<quint64>(data.constData());
        auto header = QJsonDocument::fromJson(data.mid(8, len)).object();
        for (auto it = header.begin(); it != header.end(); ++it)
        {
            if (it.key() == "__metadata__")
                continue;
            auto spec = it.value().toObject();
            auto shape = spec["shape"].toArray();
            host[it.key()] =
                reinterpret_cast<const float *>(data.constData() + 8 + len + spec["data_offsets"][0].toInt());
            if (it.key() == "shared.weight" || it.key().contains("relative_attention_bias"))
                continue;
            tensors[it.key()] = ggml_new_tensor_2d(weights.get(), GGML_TYPE_F32, shape.last().toInt(),
                                                   shape.size() == 1 ? 1 : shape.first().toInt());
        }
        storage.reset(ggml_backend_alloc_ctx_tensors(weights.get(), backend.get()));
        if (!storage)
            throw std::runtime_error("Weight allocation failed");
        for (auto [key, t] : tensors)
            ggml_backend_tensor_set(t, host.at(key), 0, ggml_nbytes(t));
    }
    const float *embedding(int id) const
    {
        return host.at("shared.weight") + 128 * id;
    }

    // T5 logarithmic relative-position buckets, shared across the three layers.
    static int bucket(int distance, bool causal)
    {
        int n = causal ? 32 : 16, exact = n / 2;
        int offset = (!causal && distance > 0) ? 16 : 0;
        int d = std::abs(distance);
        return offset +
               (d < exact ? d
                          : std::min(n - 1, exact + int(std::log(double(d) / exact) / std::log(128. / exact) * exact)));
    }
    Floats forward(const QVector<int> &src, const QVector<int> &draft)
    {
        ggml_context_ptr ctx(ggml_init({4 * 1024 * 1024, nullptr, true}));
        auto c = ctx.get();
        auto graph = ggml_new_graph(c);
        std::map<Tensor, Floats> inputs;
        auto input = [&](int a, int b, int heads) {
            auto t = ggml_new_tensor_3d(c, GGML_TYPE_F32, a, b, heads);
            ggml_set_input(t);
            inputs[t].resize(ggml_nelements(t));
            return t;
        };
        Tensor memory = nullptr;
        for (bool decoder : {false, true})
        {
            QString side = decoder ? "decoder." : "encoder.";
            auto &ids = decoder ? draft : src;
            int n = ids.size();
            auto x = input(128, n, 1);
            for (int i = 0; i < n; i++)
                std::copy_n(embedding(ids[i]), 128, inputs[x].data() + 128 * i);
            auto bias = input(n, n, 4);
            auto table = host.at(side + "block.0.layer.0.SelfAttention.relative_attention_bias.weight");
            auto &b = inputs[bias];
            for (int i = 0; i < n; i++)
                for (int j = 0; j < n; j++)
                {
                    int r = bucket(j - i, decoder);
                    for (int h = 0; h < 4; h++)
                        b[(h * n + i) * n + j] = decoder && j > i ? -1e9f : table[4 * r + h];
                }
            auto norm = [&](Tensor a, QString key) {
                return ggml_mul(c, ggml_rms_norm(c, a, 1e-6f), tensors.at(key + "layer_norm.weight"));
            };
            for (int l = 0; l < 3; l++)
            {
                auto base = side + "block." + QString::number(l) + ".layer.";
                for (int k = 0; k <= (decoder ? 1 : 0); k++)
                {
                    auto layer = base + QString::number(k) + ".";
                    auto a = norm(x, layer);
                    auto prefix = layer + (k ? "EncDecAttention." : "SelfAttention.");
                    auto project = [&](QString name, Tensor arg) {
                        auto p = ggml_mul_mat(c, tensors.at(prefix + name + ".weight"), arg);
                        return ggml_permute(c, ggml_reshape_3d(c, p, 64, 4, arg->ne[1]), 0, 2, 1, 3);
                    };
                    auto source = k ? memory : a;
                    auto key = project("k", source), query = project("q", a), value = project("v", source);
                    auto scores = ggml_mul_mat(c, key, query);
                    if (!k)
                        scores = ggml_add(c, scores, bias);
                    auto probs = ggml_soft_max(c, scores);
                    auto context = ggml_mul_mat(c, ggml_cont(c, ggml_transpose(c, value)), probs);
                    auto joined = ggml_cont_2d(c, ggml_permute(c, context, 0, 2, 1, 3), 256, n);
                    x = ggml_add(c, x, ggml_mul_mat(c, tensors.at(prefix + "o.weight"), joined));
                }
                auto layer = base + (decoder ? "2." : "1.");
                auto mid =
                    ggml_relu(c, ggml_mul_mat(c, tensors.at(layer + "DenseReluDense.wi.weight"), norm(x, layer)));
                x = ggml_add(c, x, ggml_mul_mat(c, tensors.at(layer + "DenseReluDense.wo.weight"), mid));
            }
            memory = norm(x, side + "final_");
        }
        ggml_build_forward_expand(graph, memory);
        ggml_gallocr_ptr alloc(ggml_gallocr_new(ggml_backend_get_default_buffer_type(backend.get())));
        if (!ggml_gallocr_alloc_graph(alloc.get(), graph))
            throw std::runtime_error("Graph allocation failed");
        for (auto &[t, v] : inputs)
            ggml_backend_tensor_set(t, v.data(), 0, v.size() * 4);
        if (ggml_backend_graph_compute(backend.get(), graph) != GGML_STATUS_SUCCESS)
            throw std::runtime_error("T5 inference failed");
        Floats out(ggml_nelements(memory));
        ggml_backend_tensor_get(memory, out.data(), 0, out.size() * 4);
        return out;
    }
    QJsonObject score(QJsonObject req)
    {
        auto tuning = req["tuning"].toArray(), notes = req["notes"].toArray();
        int capo = req["capo"].toInt();
        QString name = "TUNING";
        for (auto t : tuning)
            name += "_" + QString::number(t.toInt());
        auto token = [&](QString s) { return vocab.value(s).toInt(-1); };
        int tune = token(name), cap = token("CAPO_" + QString::number(capo));
        if (tune < 0 || cap < 0 || tuning.size() > 6 || tuning.isEmpty())
            throw std::runtime_error("Unsupported tuning or capo");
        struct Event
        {
            int tick, on, pitch, id;
            auto operator<=>(const Event &) const = default;
        };
        std::vector<Event> events;
        QJsonArray result;
        for (int i = 0; i < notes.size(); i++)
        {
            auto row = notes[i].toArray();
            int tick = row[0].toInt(), p = row[2].toInt();
            events.push_back({tick, 1, p, i});
            events.push_back({tick + row[1].toInt(), 0, p, i});
            result.append(QJsonArray{});
        }
        std::sort(events.begin(), events.end());
        auto tab = [&](int pitch, int s) {
            if (s < 0 || s >= tuning.size())
                return -1;
            return token(QString("TAB_%1_%2").arg(s + 1).arg(pitch - capo - tuning[s].toInt()));
        };
        for (size_t begin = 0, end; begin < events.size(); begin = end)
        {
            end = std::min(begin + 240, events.size());
            while (end < events.size() && end > begin && events[end].tick == events[end - 1].tick)
                --end;
            if (begin == end)
                throw std::runtime_error("Overfull onset");
            QVector<int> src{cap, tune}, draft{0};
            QVector<QPair<int, int>> rows;
            int tick = events[begin].tick;
            for (size_t k = begin; k < end; k++)
            {
                auto [time, on, p, id] = events[k];
                if (time != tick)
                {
                    int ts = token("TS_" + QString::number(time - tick));
                    if (ts < 0)
                        ts = token("TS_" + QString::number(qBound(1, time - tick, 960)));
                    src.append(ts < 0 ? 1 : ts);
                    draft.append(src.last());
                    tick = time;
                }
                int idToken = token(QString(on ? "NO_%1" : "NF_%1").arg(p));
                if (idToken < 0)
                    throw std::runtime_error("Unknown pitch");
                src.append(idToken);
                if (on)
                {
                    rows.append({id, int(draft.size() - 1)});
                    int choice = tab(p, notes[id][3].toInt());
                    draft.append(choice < 0 ? 1 : choice);
                }
            }
            if (rows.isEmpty())
                continue;
            src.append(3);
            auto hidden = forward(src, draft);
            for (auto [id, index] : rows)
            {
                QJsonArray scores;
                for (int s = 0; s < tuning.size(); s++)
                {
                    int tok = tab(notes[id][2].toInt(), s);
                    if (tok < 0)
                    {
                        scores.append(QJsonValue::Null);
                        continue;
                    }
                    float dot = 0;
                    for (int j = 0; j < 128; j++)
                        dot += hidden[128 * index + j] * embedding(tok)[j];
                    if (!std::isfinite(dot))
                        throw std::runtime_error("Invalid logits");
                    scores.append(dot / std::sqrt(128.f));
                }
                result[id] = scores;
            }
        }
        return {{"device", device}, {"scores", result}};
    }
};
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    try
    {
        Model model(app.arguments().contains("--cpu"));
        if (app.arguments().contains("--warm"))
            model.forward(QVector<int>(256, 1), QVector<int>(160, 1));
        std::string line;
        while (std::getline(std::cin, line))
        {
            QJsonObject response;
            try
            {
                response = model.score(QJsonDocument::fromJson(QByteArray::fromStdString(line)).object());
            }
            catch (const std::exception &e)
            {
                response = {{"error", e.what()}};
            }
            std::cout << QJsonDocument(response).toJson(QJsonDocument::Compact).constData() << std::endl;
        }
    }
    catch (const std::exception &e)
    {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
