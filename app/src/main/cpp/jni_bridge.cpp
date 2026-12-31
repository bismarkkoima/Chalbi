#include <android/native_window_jni.h>
#include <jni.h>

#include <algorithm>
#include <mutex>

#include "engine/Engine.hpp"

using namespace chalbi;

namespace {
struct Session {
    explicit Session(bool validation) : engine(validation) {}
    ~Session() { setSurface(nullptr); }
    void setSurface(ANativeWindow* next) {
        std::lock_guard lock(windowMutex);
        engine.setWindow(next); // returns once the renderer has let go of the old window
        if (window) ANativeWindow_release(window);
        window = next;
    }
    Engine engine;
    std::mutex windowMutex;
    ANativeWindow* window = nullptr;
};
std::mutex errorMutex;
std::string createError;

Session& at(jlong h) { return *reinterpret_cast<Session*>(h); }
void throwJava(JNIEnv* env, const char* what) {
    if (!env->ExceptionCheck()) env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), what);
}
// C++ exceptions must not cross into Java frames.
template <class F> auto guarded(JNIEnv* env, F fn) -> decltype(fn()) {
    try { return fn(); } catch (const std::exception& e) { throwJava(env, e.what()); }
    return decltype(fn())();
}
jfloatArray toJava(JNIEnv* env, const std::vector<float>& v) {
    jfloatArray a = env->NewFloatArray(static_cast<jsize>(v.size()));
    if (a) env->SetFloatArrayRegion(a, 0, static_cast<jsize>(v.size()), v.data());
    return a;
}
std::string toString(JNIEnv* env, jstring s) {
    const char* c = env->GetStringUTFChars(s, nullptr);
    std::string out = c ? c : "";
    if (c) env->ReleaseStringUTFChars(s, c);
    return out;
}
constexpr size_t kHeader = 12, kObject = 15; // keep in step with SceneState.kt
} // namespace

#define JNI(ret, name) extern "C" JNIEXPORT ret JNICALL Java_com_chalbi3d_engine_ChalbiNativeBridge_##name

JNI(jlong, nativeCreate)(JNIEnv*, jobject, jboolean validation) {
    try { return reinterpret_cast<jlong>(new Session(validation)); }
    catch (const std::exception& e) {
        logError(e.what());
        std::lock_guard lock(errorMutex);
        createError = e.what();
        return 0;
    }
}
JNI(jstring, nativeCreateError)(JNIEnv* env, jobject) { std::lock_guard lock(errorMutex); return env->NewStringUTF(createError.c_str()); }
JNI(void, nativeDestroy)(JNIEnv*, jobject, jlong h) {
    try { delete &at(h); } catch (const std::exception& e) { logError(e.what()); }
}
JNI(void, nativeSetSurface)(JNIEnv* env, jobject, jlong h, jobject surface) {
    guarded(env, [&] { at(h).setSurface(surface ? ANativeWindow_fromSurface(env, surface) : nullptr); });
}
JNI(void, nativeOnTouchDelta)(JNIEnv*, jobject, jlong h, jint mode, jfloat dx, jfloat dy) {
    auto& s = at(h).engine.scene();
    switch (mode) {
        case 0: s.orbit(-dx, dy); break;
        case 1: s.pan(dx, dy); break;
        case 2: s.zoom(dx); break;
        case 3: s.raise(dy); break;
        default: s.resetCamera();
    }
    at(h).engine.sceneChanged();
}
JNI(void, nativeSetInteractive)(JNIEnv* env, jobject, jlong h, jboolean on) { guarded(env, [&] { at(h).engine.setInteractive(on); }); }
JNI(void, nativeSetRenderMode)(JNIEnv* env, jobject, jlong h, jint q) {
    guarded(env, [&] { at(h).engine.setQuality(static_cast<Quality>(std::clamp<int>(q, 0, 2))); });
}
JNI(void, nativeSetPaused)(JNIEnv* env, jobject, jlong h, jboolean on) { guarded(env, [&] { at(h).engine.setPaused(on); }); }
JNI(void, nativeSetCrop)(JNIEnv* env, jobject, jlong h, jfloat l, jfloat t, jfloat r, jfloat b) {
    guarded(env, [&] { at(h).engine.setCrop({l, t, r, b}); });
}
JNI(void, nativeSetScene)(JNIEnv* env, jobject, jlong h, jfloatArray packed) {
    std::vector<float> v(static_cast<size_t>(env->GetArrayLength(packed)));
    env->GetFloatArrayRegion(packed, 0, static_cast<jsize>(v.size()), v.data());
    guarded(env, [&] {
        if (v.size() < kHeader || (v.size() - kHeader) % kObject) throw std::runtime_error("Bad scene data.");
        TerrainParams t{static_cast<int>(v[0]), static_cast<uint32_t>(v[1]), v[2], v[3], v[4]};
        Environment e{v[5], v[6], v[7], v[8], v[9], v[10] > 0.5f, v[11]};
        std::vector<Primitive> p;
        for (size_t i = kHeader; i < v.size(); i += kObject) {
            const float* o = &v[i];
            p.push_back({{o[3], o[4], o[5], o[6]}, {o[7], o[8], o[9], o[10]}, static_cast<int>(o[0]), static_cast<int>(o[1]), static_cast<int>(o[2]), 0,
                         {o[11], o[12], o[13], o[14]}});
        }
        at(h).engine.scene().setScene(t, e, std::move(p));
        at(h).engine.sceneChanged();
    });
}
JNI(jfloatArray, nativeGetScene)(JNIEnv* env, jobject, jlong h) {
    const auto s = at(h).engine.scene().snapshot().scene;
    std::vector<float> v{static_cast<float>(s.terrain.preset), static_cast<float>(s.terrain.seed), s.terrain.height, s.terrain.roughness,
                         s.terrain.erosion, s.env.sunAzimuth, s.env.sunElevation, s.env.haze, s.env.clouds, s.env.exposure, s.env.water ? 1.f : 0.f, s.env.dust};
    for (const auto& p : s.primitives) {
        v.insert(v.end(), {static_cast<float>(p.type), static_cast<float>(p.boolOp), static_cast<float>(p.materialId)});
        v.insert(v.end(), p.positionRadius, p.positionRadius + 4);
        v.insert(v.end(), p.colorRough, p.colorRough + 4);
        v.insert(v.end(), p.detail, p.detail + 4);
    }
    return toJava(env, v);
}
// origin, lower-left ray, horizontal, vertical: enough for the overlay to project exactly as the renderer does.
JNI(jfloatArray, nativeGetCamera)(JNIEnv* env, jobject, jlong h, jfloat aspect) {
    const auto s = at(h).engine.scene().snapshot();
    const auto u = SceneManager::buildUniforms(s.scene, *s.heights, aspect);
    std::vector<float> v;
    for (const float* p : {u.origin, u.lowerLeft, u.horizontal, u.vertical}) v.insert(v.end(), p, p + 3);
    return toJava(env, v);
}
JNI(jfloatArray, nativeGetHeights)(JNIEnv* env, jobject, jlong h, jint n) {
    const auto s = at(h).engine.scene().snapshot();
    std::vector<float> v;
    v.reserve(static_cast<size_t>(n) * n);
    for (int z = 0; z < n; z++)
        for (int x = 0; x < n; x++) {
            auto world = [n](int i) { return (2.f * i / (n - 1) - 1.f) * kTerrainHalf; };
            v.push_back((s.heights->sample(world(x), world(z)) - kSeaLevel) * s.scene.terrain.height);
        }
    return toJava(env, v);
}
JNI(jfloatArray, nativeGetStatus)(JNIEnv* env, jobject, jlong h) {
    const auto s = at(h).engine.status();
    return toJava(env, {static_cast<float>(s.sample), static_cast<float>(s.samples), static_cast<float>(s.tilesPerFrame), s.gpuMs, s.failed ? 1.f : 0.f});
}
JNI(jstring, nativeGetError)(JNIEnv* env, jobject, jlong h) { return env->NewStringUTF(at(h).engine.error().c_str()); }
JNI(jstring, nativeGetDiagnostics)(JNIEnv* env, jobject, jlong h) { return env->NewStringUTF(at(h).engine.diagnostics().c_str()); }
// {width, height, ARGB pixels...}; maxSide 0 keeps full size.
JNI(jintArray, nativeCapture)(JNIEnv* env, jobject, jlong h, jint maxSide) {
    return guarded(env, [&]() -> jintArray {
        const auto p = at(h).engine.capture(static_cast<uint32_t>(maxSide));
        if (p.rgba.empty()) return nullptr;
        std::vector<jint> out(2 + p.rgba.size() / 4);
        out[0] = static_cast<jint>(p.width); out[1] = static_cast<jint>(p.height);
        for (size_t i = 0; i < p.rgba.size(); i += 4)
            out[2 + i / 4] = static_cast<jint>(0xff000000u | p.rgba[i] << 16 | p.rgba[i + 1] << 8 | p.rgba[i + 2]);
        jintArray a = env->NewIntArray(static_cast<jsize>(out.size()));
        if (a) env->SetIntArrayRegion(a, 0, static_cast<jsize>(out.size()), out.data());
        return a;
    });
}
JNI(void, nativeSave)(JNIEnv* env, jobject, jlong h, jstring path) {
    const auto p = toString(env, path);
    guarded(env, [&] { at(h).engine.scene().save(p); });
}
JNI(void, nativeLoad)(JNIEnv* env, jobject, jlong h, jstring path) {
    const auto p = toString(env, path);
    guarded(env, [&] { at(h).engine.scene().load(p); at(h).engine.sceneChanged(); });
}
