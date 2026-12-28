// Desktop helper. One JSON request on stdin, one JSON result on stdout.
// Time coordinates are relative to the original WAV, including leading silence.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <vector>

namespace {
using namespace std;
constexpr int rate = 11025, hop = 110, bins = 1250;
constexpr double pi = numbers::pi;
using Spectrum = array<float, bins>;
double seconds(int i) { return double(i) * hop / rate; }
double midi(double bin) { return 69 + 12 * log2(bin * rate / (4096 * 440.)); }

double i0(double x) {
    double sum = 1, term = 1;
    for (int i = 1; i <= 18; ++i) {
        term *= x*x/(4*i*i);
        sum += term;
    }
    return sum;
}

// Match resample_poly's centered Kaiser(beta=5) low-pass, including zero edges.
vector<float> audio(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.read(4) != "RIFF" ||
        !file.seek(8) || file.read(4) != "WAVE") throw runtime_error("Expected PCM WAV");
    int hz = 0, channels = 0;
    qint64 bytes = 0;
    while (!file.atEnd()) {
        const auto header = file.read(8);
        if (header.size() != 8) break;
        const auto size = qFromLittleEndian<quint32>(header.data()+4);
        const auto start = file.pos();
        if (start + size > file.size()) throw runtime_error("Truncated chunk");
        if (header.startsWith("fmt ") && size >= 16) {
            const auto fmt = file.read(16);
            if (fmt.size()!=16 || qFromLittleEndian<quint16>(fmt.data())!=1 ||
                qFromLittleEndian<quint16>(fmt.data()+14)!=16) throw runtime_error("Expected PCM16");
            channels = qFromLittleEndian<quint16>(fmt.data()+2);
            hz = qFromLittleEndian<quint32>(fmt.data()+4);
        } else if (header.startsWith("data")) {
            bytes = size;
            break;
        }
        if (!file.seek(start + size + (size & 1))) break;
    }
    if (hz < 8000 || hz > 192000 || channels < 1 || channels > 8 ||
        !bytes || bytes % (2*channels)) throw runtime_error("Invalid WAV data");
    const auto *data = file.map(file.pos(), bytes);
    if (!data) throw runtime_error("Cannot map audio");
    const qint64 length = bytes / (2*channels);
    const int divisor = gcd(rate,hz), up = rate/divisor, down = hz/divisor;
    const int scale = max(up,down), half = 10*scale;
    vector<double> fir(2*half+1);
    for (int j=-half; j<=half; ++j) {
        const double x = pi*j/scale, t = double(j)/half;
        fir[j+half] = (j ? sin(x)/x : 1.) * i0(5*sqrt(1-t*t));
    }
    const double gain = up / accumulate(fir.begin(),fir.end(),0.) / channels;
    vector<float> y((length*up+down-1)/down);
    for (qint64 i=0; i<qint64(y.size()); ++i) {
        const qint64 pos = i*down;
        double value = 0;
        for (auto j=max<qint64>(0,(pos-half+up-1)/up); j<=min(length-1,(pos+half)/up); ++j) {
            int sample = 0;
            for (int c=0; c<channels; ++c)
                sample += qFromLittleEndian<qint16>(data+2*(j*channels+c));
            value += sample * fir[half+pos-j*up];
        }
        y[i] = float(value*gain);
    }
    return y;
}

class Transform {
    using Complex = complex<double>;
    int n, width;
    vector<int> reverse;
    vector<Complex> roots, buffer;
    vector<double> window;
public:
    Transform(int n, int width) : n(n), width(width), reverse(n), roots(n/2), buffer(n), window(width) {
        for (int k=1; k<n; ++k) reverse[k] = reverse[k/2]/2 + (k%2)*(n/2);
        for (int k=0; k<n/2; ++k) roots[k] = polar(1.,-2*pi*k/n);
        for (int k=0; k<width; ++k) window[k] = .5-.5*cos(2*pi*k/(width-1));
    }
    template<size_t N> void frame(const vector<float> &y, int index, array<float,N> &out) {
        fill(buffer.begin(), buffer.end(), Complex{});
        const qint64 start = qint64(index)*hop-width/2;
        for (int k=0; k<width; ++k)
            if (start+k>=0 && start+k<qint64(y.size()))
                buffer[reverse[k]] = float(y[start+k]*window[k]);
        for (int step=1; step<n; step*=2) {
            for (int j=0; j<n; j+=2*step) {
                for (int k=0; k<step; ++k) {
                    const auto a = buffer[j+k], b = buffer[j+k+step]*roots[k*(n/(step*2))];
                    buffer[j+k] = a+b;
                    buffer[j+k+step] = a-b;
                }
            }
        }
        for (size_t k=0; k<N; ++k) out[k] = float(sqrt(norm(buffer[k]))*4/width);
    }
};

// Height, distance, then prominence in the same order as scipy.signal.find_peaks.
template<class Values> vector<int> peaks(const Values &v, int distance, float height=0, float prominence=0) {
    const int n = int(v.size());
    vector<int> candidates, result;
    for (int i=1; i<n-1; ++i) {
        if (v[i]<height || v[i]<=v[i-1]) continue;
        int right=i;
        while (right+1<n && v[right+1]==v[i]) ++right;
        if (right+1<n && v[i]>v[right+1]) candidates.push_back((i+right)/2);
        i=right;
    }
    sort(candidates.begin(),candidates.end(),[&](int a,int b){
        return v[a]==v[b] ? a>b : v[a]>v[b];
    });
    vector<bool> taken(n);
    for (int i : candidates) {
        if (taken[i]) continue;
        fill(taken.begin()+max(0,i-distance+1),taken.begin()+min(n,i+distance),true);
        if (prominence>0) {
            int l=i, r=i;
            while (l>0 && v[l-1]<=v[i] && v[l]>v[i]-prominence) --l;
            while (r+1<n && v[r+1]<=v[i] && v[r]>v[i]-prominence) ++r;
            if (max(v[l],v[r])>v[i]-prominence) continue;
        }
        result.push_back(i);
    }
    sort(result.begin(),result.end());
    return result;
}

double interpolated(const Spectrum &v,int k) {
    const double denominator = v[k-1]-2*v[k]+v[k+1];
    return midi(k+(denominator ? .5*(v[k-1]-v[k+1])/denominator : 0.));
}

QJsonArray inspect(const Spectrum &frame, const QJsonArray &filter) {
    QJsonArray result;
    for (int k : peaks(frame,3,60)) {
        if (k<=25 || frame[k]<=85) continue;
        int pitch = int(nearbyint(midi(k)));
        if (filter.isEmpty() || filter.contains(pitch))
            result.append(QJsonArray{pitch,int(nearbyint(frame[k]/50))});
    }
    return result;
}

QJsonArray signature(const Spectrum &before, const Spectrum &after) {
    auto ids = peaks(after,4);
    stable_sort(ids.begin(),ids.end(),[&](int a,int b){
        return after[a]-.7*before[a] > after[b]-.7*before[b];
    });
    const auto floor = max(100.f,.035f * *max_element(after.begin(),after.end()));
    QJsonArray result;
    for (int k : ids) {
        if (k<27 || after[k]<floor) continue;
        const auto p = interpolated(after,k);
        if (p>90) continue;
        result.append(QJsonArray{int(nearbyint(p)),int(nearbyint(after[k]/100)),before[k]>.62*after[k]});
        if (result.size()==7) break;
    }
    return result;
}

// Per-note partial tracking on the source clock. Included after Transform.
struct DecayBand {
    int bin = 0;
    double peak = 0, fast = 0, slow = 0, k1 = 0, k2 = 0;
    double predict(double t) const { return fast*exp(-k1*t)+slow*exp(-k2*t); }

    // Fit non-negative fast and slow components over the early sustain.
    void fit(const vector<double> &levels) {
        double best = 1e30;
        for (double a : {4., 10., 24.}) for (double b : {.2, .7, 1.6, 3.}) {
            double xx=0, yy=0, xy=0, xz=0, yz=0;
            for (int i=0; i<int(levels.size()); ++i) {
                double x=exp(-a*seconds(i)), y=exp(-b*seconds(i));
                xx+=x*x; yy+=y*y; xy+=x*y; xz+=x*levels[i]; yz+=y*levels[i];
            }
            double u=max(0.,(xz*yy-yz*xy)/(xx*yy-xy*xy));
            double v=max(0.,(yz-u*xy)/yy);
            if (!v) u=xz/xx;
            double loss=u*u*xx+v*v*yy+2*u*v*xy-2*(u*xz+v*yz);
            if (loss<best) {
                fast=u; slow=v; k1=a; k2=b; best=loss;
            }
        }
    }
};

struct DecayVoice {
    QString id;
    int start, stop;
    double hz;
    vector<DecayBand> partials;
    vector<array<float,8>> levels;
    vector<unsigned> shared;
    vector<double> strength;
};

QJsonObject trackDecay(const QJsonObject &request) {
    const auto samples=audio(request["wav"].toString());
    const int frames=int(samples.size()/hop)+1;
    vector<DecayVoice> notes;
    vector<vector<int>> active(frames);
    auto frame=[&](double t) { return int(round(clamp(t,0.,seconds(frames))*rate/hop)); };
    for (auto entry : request["decay"].toArray()) {
        auto n=entry.toObject();
        int pitch=n["pitch"].toInt();
        int first=frame(n["onset"].toDouble()), last=frame(n["until"].toDouble());
        if (pitch<28 || pitch>96 || last-first<20) continue;
        DecayVoice v{n["eventId"].toString(),first,last,440.*exp2((pitch-69)/12.)};
        v.levels.resize(last-first);
        v.shared.resize(last-first);
        v.strength.resize(last-first);
        for (int i=first;i<last;++i) active[i].push_back(int(notes.size()));
        notes.push_back(move(v));
    }
    // Cache only the frames needed to initialise each fingerprint.
    Transform fft(2048,880);
    using Frame=array<float,1025>;
    array<Frame,10> recent{};
    for (int i=0;i<frames;++i) {
        if (active[i].empty()) continue;
        Frame &f=recent[i%10];
        fft.frame(samples,i,f);
        for (int k : active[i]) {
            auto &v=notes[k];
            int j=i-v.start;
            if (j==9) {
                double top=0;
                for (int h=1;h<=8;++h) {
                    double center=v.hz*h*2048/rate;
                    if (center>1000) break;
                    int radius=max(1,int(round(center*.012)));
                    DecayBand band;
                    for (int b=int(round(center))-radius;b<=int(round(center))+radius;++b) {
                        double sum=0;
                        for (int m=0;m<6;++m) sum+=recent[(i-m)%10][b]/6.;
                        if (sum>band.peak) { band.peak=sum; band.bin=b; }
                    }
                    v.partials.push_back(band);
                    top=max(top,band.peak);
                }
                for (auto &b : v.partials)
                    if (b.peak<max(90.,top*.055)) b.peak=0;
            }
            if (j<9) continue;
            for (int h=0;h<int(v.partials.size());++h) {
                auto &b=v.partials[h];
                if (!b.peak) continue;
                for (int m=j==9 ? 9 : 0;m>=0;--m)
                    v.levels[j-m][h]=recent[(i-m)%10][b.bin];
                if (j==16) {
                    vector<double> early;
                    for (int t=4;t<=16;++t) early.push_back(v.levels[t][h]);
                    b.fit(early);
                }
            }
        }
        // Joint non-negative least squares by projected coordinate descent.
        // Each column is the expected partial spectrum of one active voice.
        struct Column { int index; vector<pair<int,double>> rows; double norm=0, gain=0; };
        vector<Column> columns;
        array<double,1025> residual{};
        array<int,1025> owner{};
        for (int k : active[i]) {
            auto &v=notes[k];
            int j=i-v.start;
            Column c{k};
            for (int h=0;h<int(v.partials.size());++h) {
                auto &b=v.partials[h];
                if (!b.peak) continue;
                int row=b.bin;
                for (int r=max(1,b.bin-3);r<=min(1023,b.bin+3);++r)
                    if (owner[r]) { row=r; break; }
                if (owner[row]) {
                    v.shared[j]|=1u<<h;
                    int code=owner[row]-1;
                    auto &other=notes[code/8];
                    other.shared[i-other.start]|=1u<<(code%8);
                } else owner[row]=1+k*8+h;
                double x=j<16 ? b.peak : b.predict(seconds(j-4));
                c.rows.emplace_back(row,x);
                c.norm+=x*x;
                residual[row]=f[row];
            }
            if (c.norm>1.) columns.push_back(move(c));
        }
        for (int pass=0;pass<8;++pass) for (auto &c : columns) {
            double dot=0;
            for (auto [r,x] : c.rows) dot+=x*residual[r];
            double delta=max(-c.gain,dot/c.norm);
            c.gain+=delta;
            for (auto [r,x] : c.rows) residual[r]-=delta*x;
        }
        for (auto &c : columns) notes[c.index].strength[i-notes[c.index].start]=c.gain;
    }
    QJsonObject results;
    for (const auto &v : notes) {
        QJsonArray model, states, bands;
        for (int h=0;h<int(v.partials.size());++h) {
            const auto &b=v.partials[h];
            if (!b.peak) continue;
            model.append(QJsonArray{h+1,b.bin*rate/2048.,b.fast,b.k1,b.slow,b.k2});
        }
        QString state;
        int silence=0, masked=0;
        double offset=0;
        bool renewed=false;
        for (int j=0;j<v.stop-v.start;++j) {
            int visible=0, quiet=0, strong=0, rise=0;
            QJsonArray used;
            for (int h=0;h<int(v.partials.size());++h) {
                const auto &b=v.partials[h];
                if (!b.peak || j<16 || (v.shared[j]&(1u<<h))) continue;
                double expected=b.predict(seconds(j-4)), actual=v.levels[j][h];
                if (expected<max(75.,.09*b.peak)) continue;
                ++visible;
                used.append(h);
                quiet+=actual<min(.16*b.peak,.24*expected);
                strong+=v.levels[j-6][h]>.38*expected;
                rise+=actual>1.7*expected && actual>2*v.levels[j-5][h] && actual>.35*b.peak;
            }
            QString next=j<5 ? "attack" : j<16 ? "sustain" : "decay";
            if (j>=16 && visible<2) { next="masked"; ++masked; }
            if (rise>=2) { next="possible-repluck"; renewed=true; }
            if (visible>=2 && quiet==visible && (silence || strong>=2)) {
                if (++silence==8) {
                    offset=seconds(v.start+j-8);
                    bands=used;
                    next="release";
                }
            } else silence=0;
            if (next!=state) {
                states.append(QJsonArray{j,next});
                state=next;
            }
            if (offset) break;
        }
        int drop=offset ? int(round(offset*rate/hop))-v.start+1 : 0;
        double gain=drop ? v.strength[drop] : 0;
        results[v.id]=QJsonObject{{"model",model},{"states",states},{"maskedFrames",masked},
            {"offset",offset},{"bands",bands},{"gain",gain},
            {"confident",offset>0 && !renewed && gain<.32 && v.strength[drop-6]>.45}};
    }
    return {{"version",1},{"step",seconds(1)},{"tracks",results}};
}

QJsonObject analyze(const QJsonObject &request) {
    if (request.contains("decay")) return trackDecay(request);
    const auto samples = audio(request["wav"].toString());
    const int count = int(samples.size()/hop)+1;
    const bool debug = request["diagnostics"].toBool();
    vector<float> flux(count);
    Transform shortFft(512,384), longFft(4096,1600);
    array<array<float,257>,3> history{};
    for (int i=0; i<count; ++i) {
        array<float,257> frame;
        shortFft.frame(samples,i,frame);
        auto &prev = history[i%3];
        double sum=0;
        for (int k=0; k<257; ++k) {
            float current = powf(frame[k]+2,.4f);
            sum += max(0.f,current-prev[k]);
            prev[k] = current;
        }
        if (i>=3) flux[i-1]=float(sum);
    }
    const auto markers = peaks(flux,7,80,45), attacks = peaks(flux,6,85,40);
    QJsonObject result{{"version",1},{"frames",count},{"attackCount",int(attacks.size())}};
    QJsonArray timeline, signatures, views, probes, tuning;
    map<int,QJsonArray> models, onsets;
    for (auto n : request["models"].toArray()) {
        const auto row = n.toArray();
        const double t = row[0].toDouble();
        if (t>=0 && t<=seconds(count)) models[int(t/4)].append(row);
    }
    for (int i : markers) onsets[int(seconds(i)/4)].append(QJsonArray{i,flux[i]>230});
    for (int i=0; i*4<seconds(count); ++i)
        timeline.append(QJsonObject{{"start",4*i},{"peaks",onsets[i]},{"models",models[i]}});
    result["comparison"] = timeline;

    // Reuse each long transform across all requests. No whole-song spectrogram in memory.
    map<int,vector<QJsonArray>> events;
    map<int,QJsonArray> inspections;
    vector<bool> needed(count,debug);
    auto require = [&](int i) {
        fill(needed.begin()+max(0,i-10),needed.begin()+min(count,i+10),true);
    };
    if (debug) for (int i : attacks) require(i);
    for (auto time : request["times"].toArray()) {
        const double t = time.toDouble();
        if (t<0 || t>seconds(count-1)) continue;
        int i = int(t*rate/hop);
        while (i<count-1 && seconds(i)<t) ++i;
        inspections[i].append(t);
        needed[i]=true;
    }
    for (auto value : request["events"].toArray()) {
        auto event = value.toArray();
        const double t = event[1].toDouble();
        if (t<0 || t>seconds(count) || event[2].toInt()<28 || event[2].toInt()>96) continue;
        int i = min(count-1,int(round(t*rate/hop)));
        // Measure around the closest detected attack within 50 ms. Never move the note.
        auto it = lower_bound(attacks.begin(),attacks.end(),i);
        int nearest = -1;
        if (it!=attacks.end()) nearest=*it;
        if (it!=attacks.begin() && (nearest<0 || i-it[-1]<nearest-i)) nearest=it[-1];
        if (nearest<0 || abs(seconds(nearest)-t)>.05) nearest=-1;
        event.append(nearest>=0);
        if (nearest>=0) i=nearest;
        events[i].push_back(event);
        require(i);
    }
    const auto filter = request["pitches"].toArray(), probeIds = request["probes"].toArray();
    vector<Spectrum> ring(21);
    auto at = [&](int j) -> Spectrum& { return ring[j%21]; };
    QJsonObject measurements;
    map<int,vector<double>> tuningSamples;
    for (int j=0; j<count+9; ++j) {
        if (j<count && needed[j]) {
            auto &s = at(j);
            longFft.frame(samples,j,s);
            if (debug) {
                if (probeIds.contains(j)) {
                    QJsonArray values;
                    for (float v : s) values.append(v);
                    probes.append(QJsonArray{j,values});
                }
                const int k = int(max_element(s.begin()+25,s.begin()+350)-s.begin());
                if (s[k]>0 && fmod(seconds(j),10.)!=0) {
                    const auto p=interpolated(s,k);
                    if (isfinite(p)) tuningSamples[int(seconds(j)/10)].push_back(p-nearbyint(p));
                }
            }
            if (auto it=inspections.find(j); it!=inspections.end())
                for (auto time : it->second) views.append(QJsonArray{time,j,inspect(s,filter)});
        }
        const int i=j-9;
        if (i<0) continue;
        const bool examine = debug && binary_search(attacks.begin(),attacks.end(),i);
        if (!examine && !events.contains(i)) continue;
        auto average = [&](int first,int last) {
            Spectrum v{};
            first=max(0,first);
            last=min(count,last);
            for (int z=first; z<last; ++z)
                for (int k=0; k<bins; ++k) v[k]+=at(z)[k];
            if (last>first) for (float &x : v) x/=last-first;
            return v;
        };
        const auto u=average(i-10,i-3), v=average(i+3,i+10);
        const auto ranked=signature(u,v);
        if (examine) signatures.append(QJsonArray{i,ranked});
        if (!events.contains(i)) continue;
        const float strongest=*max_element(v.begin(),v.end());
        const auto local=inspect(at(i),{});
        for (const auto &event : events.at(i)) {
            const int pitch=event[2].toInt();
            const int bin=int(round(440.*exp2((pitch-69)/12.)*4096/rate));
            const int k=int(max_element(v.begin()+bin-2,v.begin()+bin+3)-v.begin());
            int rank=0;
            bool present=false;
            for (auto row : local) if (row.toArray()[0].toInt()==pitch) present=true;
            for (int r=0; r<ranked.size(); ++r)
                if (ranked[r].toArray()[0].toInt()==pitch) { rank=r+1; break; }
            measurements[event[0].toString()]=QJsonObject{
                {"frame",i},{"attack",event[3]},{"flux",flux[i]},{"rank",rank},{"present",present},
                {"before",u[k]},{"after",v[k]},{"relative",v[k]/max(1.f,strongest)},
                {"continuing",u[k]>.62*v[k]},{"complete",i>=10 && i+9<count}};
        }
    }
    result["measurements"]=measurements;
    result["inspections"]=views;
    if (debug) {
        QJsonArray trace;
        for (float v : flux) trace.append(v);
        for (auto &[block,values] : tuningSamples) {
            sort(values.begin(),values.end());
            QJsonArray row{10*block};
            for (double q : {.1,.25,.5,.75,.9}) {
                const auto p=(values.size()-1)*q;
                row.append(lerp(values[size_t(p)],values[size_t(ceil(p))],p-floor(p)));
            }
            tuning.append(row);
        }
        result["tuning"]=tuning;
        result["flux"]=trace;
        result["probes"]=probes;
        result["signatures"]=signatures;
    }
    return result;
}
} // namespace

int main() {
    try {
        QFile input;
        if (!input.open(stdin,QIODevice::ReadOnly)) return 2;
        const auto doc=QJsonDocument::fromJson(input.readAll());
        if (!doc.isObject()) throw runtime_error("Expected a JSON request");
        const auto data=QJsonDocument(analyze(doc.object())).toJson(QJsonDocument::Compact);
        return fwrite(data.constData(),1,data.size(),stdout)==size_t(data.size()) ? 0 : 3;
    } catch (const std::exception &error) {
        fprintf(stderr,"Spectrum analysis failed: %s\n",error.what());
        return 1;
    }
}
