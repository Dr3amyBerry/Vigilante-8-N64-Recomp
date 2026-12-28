// The editor of cars and of tracks for the launcher of Android. It only passes on what v8_editor says.

#include "v8_editor.h"

#include <jni.h>

#include <algorithm>
#include <fstream>
#include <iterator>

namespace {
    namespace editor = v8::editor;

    // As bytes in UTF-8: the names inside a model can have anything, and Java doesn't forgive it.
    std::string text_of(JNIEnv* env, jbyteArray value) {
        std::string text(value != nullptr ? size_t(env->GetArrayLength(value)) : 0, '\0');
        if (!text.empty()) env->GetByteArrayRegion(value, 0, jsize(text.size()), reinterpret_cast<jbyte*>(text.data()));
        return text;
    }

    jbyteArray java_text(JNIEnv* env, const std::string& text) {
        const jbyteArray value = env->NewByteArray(jsize(text.size()));
        if (value != nullptr) env->SetByteArrayRegion(value, 0, jsize(text.size()), reinterpret_cast<const jbyte*>(text.data()));
        return value;
    }

    bool read_file(const std::filesystem::path& path, std::string& data) {
        std::error_code error;
        if (!std::filesystem::is_regular_file(path, error)) return false;
        std::ifstream file(path, std::ios::binary);
        data.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        return file.good() || file.eof();
    }
}

#define EDITOR(type, name) extern "C" JNIEXPORT type JNICALL Java_com_v8recomp_launcher_CarEditor_##name

// The first line has the names of the sections, and the others, the folder and the name of each car.
EDITOR(jbyteArray, nativeList)(JNIEnv* env, jclass, jbyteArray cars, jboolean spanish) {
    editor::language(spanish);
    std::string text;
    for (int i = 0; i < editor::sections(); i++) text += (i > 0 ? "\t" : "") + editor::section_name(editor::Section(i));
    for (editor::Entry& car : editor::list(text_of(env, cars))) {
        std::replace_if(car.name.begin(), car.name.end(), [](char c) { return c == '\t' || c == '\n'; }, ' ');
        text += "\n" + car.id + "\t" + car.name;
    }
    return java_text(env, text);
}

// The next functions are for the tracks, or for the cars.
EDITOR(void, nativeTracks)(JNIEnv*, jclass, jboolean yes) { editor::tracks(yes); }
EDITOR(jbyteArray, nativeCreate)(JNIEnv* env, jclass, jbyteArray tracks) { return java_text(env, editor::create(text_of(env, tracks))); }
EDITOR(jbyteArray, nativeOpen)(JNIEnv* env, jclass, jbyteArray cars, jbyteArray id) { return java_text(env, editor::open(text_of(env, cars), text_of(env, id))); }

// The other files that the model needs have to be next to it.
EDITOR(jbyteArray, nativeImport)(JNIEnv* env, jclass, jbyteArray cars, jbyteArray jfile) {
    const std::filesystem::path path = text_of(env, jfile);
    std::string data;
    read_file(path, data);
    return java_text(env, editor::import(text_of(env, cars), path.filename().string(), data, [&](const std::string& name, std::string& content) { return read_file(path.parent_path() / name, content); }));
}

EDITOR(jbyteArray, nativeSave)(JNIEnv* env, jclass) { return java_text(env, editor::save()); }
EDITOR(jbyteArray, nativeRemove)(JNIEnv* env, jclass, jbyteArray cars, jbyteArray id) { return java_text(env, editor::remove(text_of(env, cars), text_of(env, id))); }
EDITOR(void, nativeClose)(JNIEnv*, jclass) { editor::close(); }
EDITOR(jbyteArray, nativeDescribe)(JNIEnv* env, jclass, jint section) { return java_text(env, editor::describe(editor::Section(section))); }
EDITOR(jbyteArray, nativePress)(JNIEnv* env, jclass, jint row) { return java_text(env, editor::press(row)); }
EDITOR(jbyteArray, nativeStep)(JNIEnv* env, jclass, jint row, jint amount) { return java_text(env, editor::step(row, amount)); }
EDITOR(jbyteArray, nativeSlide)(JNIEnv* env, jclass, jint row, jfloat at) { return java_text(env, editor::slide(row, at)); }
EDITOR(jbyteArray, nativeType)(JNIEnv* env, jclass, jint row, jbyteArray text) { return java_text(env, editor::type(row, text_of(env, text))); }

EDITOR(jbyteArray, nativeFile)(JNIEnv* env, jclass, jint row, jbyteArray jfile) {
    const std::filesystem::path path = text_of(env, jfile);
    std::string data;
    read_file(path, data);
    return java_text(env, editor::file(row, path.filename().string(), data, [&](const std::string& name, std::string& content) { return read_file(path.parent_path() / name, content); }));
}

// The first number is the rate. Null: there's nothing to listen to.
EDITOR(jshortArray, nativeSound)(JNIEnv* env, jclass, jint row) {
    std::vector<int16_t> samples;
    int rate = 0;
    if (!editor::sound(row, samples, rate)) return nullptr;
    samples.insert(samples.begin(), int16_t(rate));
    const jshortArray value = env->NewShortArray(jsize(samples.size()));
    if (value != nullptr) env->SetShortArrayRegion(value, 0, jsize(samples.size()), samples.data());
    return value;
}

EDITOR(void, nativeDraw)(JNIEnv* env, jclass, jintArray pixels, jint width, jint height, jint section) {
    if (width < 1 || height < 1 || env->GetArrayLength(pixels) < width * height) return;
    std::vector<uint32_t> view(size_t(width) * height);
    editor::draw(view.data(), width, height, editor::Section(section));
    env->SetIntArrayRegion(pixels, 0, width * height, reinterpret_cast<const jint*>(view.data()));
}
EDITOR(void, nativeTurn)(JNIEnv*, jclass, jfloat across, jfloat down) { editor::turn(across, down); }
EDITOR(void, nativePan)(JNIEnv*, jclass, jfloat across, jfloat down) { editor::pan(across, down); }
EDITOR(jboolean, nativePaint)(JNIEnv*, jclass, jfloat x, jfloat y, jfloat shape, jint section, jint moment) { return editor::paint(x, y, shape, editor::Section(section), editor::Moment(moment)); }
EDITOR(void, nativeZoom)(JNIEnv*, jclass, jfloat times) { editor::zoom(times); }
