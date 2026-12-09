#include "app/android_setup.h"

#if defined(__ANDROID__)

#include <jni.h>

#include <SDL3/SDL_events.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_system.h>
#include <SDL3/SDL_timer.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "retroeng/core/log.h"
#include "retroeng/platform/file_dialogs.h"
#include "storage/tree_paths.h"

namespace skynet::app {

namespace {

using retroeng::Log;
using retroeng::platform::PickedTree;
using retroeng::platform::PickKind;
using storage::FolderAccess;

constexpr const char* log_category = "Setup";
constexpr const char* ui_class = "org.skynet.app.SetupUi";
/// The primary storage's usual root, when the app's folder does not tell.
constexpr const char* default_primary = "/storage/emulated/0";
/// How often the picker's answer is looked for.
constexpr Uint32 pick_poll_ms = 50;
constexpr jint answer_yes = 0;
/// SetupUi.choose's "leave" answer.
constexpr int left_list = -1;

// Signatures of SetupUi.java's methods.
constexpr const char* sig_ask =
    "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;"
    "Ljava/lang/String;Ljava/lang/String;)I";
constexpr const char* sig_tell =
    "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;)V";
constexpr const char* sig_choose =
    "(Landroid/app/Activity;Ljava/lang/String;[Ljava/lang/String;"
    "Ljava/lang/String;)I";
constexpr const char* sig_progress =
    "(Landroid/app/Activity;Ljava/lang/String;Ljava/lang/String;II)V";
constexpr const char* sig_activity_void = "(Landroid/app/Activity;)V";
constexpr const char* sig_activity_int = "(Landroid/app/Activity;)I";
constexpr const char* sig_activity_bool = "(Landroid/app/Activity;)Z";

/// SetupUi.java from SDL's main thread: the activity and the class held as
/// global references for the setup's length.
class Java {
public:
    Java() : env_(static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())) {
        if (!env_) {
            return;
        }
        auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
        if (!activity) {
            return;
        }
        activity_ = env_->NewGlobalRef(activity);
        env_->DeleteLocalRef(activity);
        class_ = load();
    }

    ~Java() {
        if (class_) {
            env_->DeleteGlobalRef(class_);
        }
        if (activity_) {
            env_->DeleteGlobalRef(activity_);
        }
    }

    Java(const Java&) = delete;
    Java& operator=(const Java&) = delete;

    bool ready() const { return class_ != nullptr; }
    JNIEnv* env() const { return env_; }
    jobject activity() const { return activity_; }
    jclass type() const { return class_; }

    /// SetupUi's method; null (logged, the exception cleared) when missing.
    jmethodID method(const char* name, const char* signature) const {
        const jmethodID id = env_->GetStaticMethodID(class_, name, signature);
        if (failed(name) || !id) {
            return nullptr;
        }
        return id;
    }

    /// A Java string; the caller deletes it.
    jstring text(const std::string& value) const {
        return env_->NewStringUTF(value.c_str());
    }

    /// A Java exception is logged, cleared and reported.
    bool failed(const char* what) const {
        if (!env_->ExceptionCheck()) {
            return false;
        }
        env_->ExceptionDescribe();
        env_->ExceptionClear();
        Log::error(log_category, std::string("SetupUi.") + what + " failed");
        return true;
    }

private:
    // Through the activity's class loader: SDL's thread may see only system
    // classes with FindClass.
    jclass load() {
        jclass activity_class = env_->GetObjectClass(activity_);
        const jmethodID get_loader = env_->GetMethodID(
            activity_class, "getClassLoader", "()Ljava/lang/ClassLoader;");
        env_->DeleteLocalRef(activity_class);
        jobject loader = failed("getClassLoader") || !get_loader
                             ? nullptr
                             : env_->CallObjectMethod(activity_, get_loader);
        if (failed("getClassLoader") || !loader) {
            return nullptr;
        }

        jclass loader_class = env_->FindClass("java/lang/ClassLoader");
        const jmethodID load_class =
            loader_class ? env_->GetMethodID(loader_class, "loadClass",
                                             "(Ljava/lang/String;)Ljava/lang/Class;")
                         : nullptr;
        if (loader_class) {
            env_->DeleteLocalRef(loader_class);
        }
        if (failed("loadClass") || !load_class) {
            env_->DeleteLocalRef(loader);
            return nullptr;
        }

        jstring name = text(ui_class);
        auto found = static_cast<jclass>(env_->CallObjectMethod(loader, load_class, name));
        env_->DeleteLocalRef(name);
        env_->DeleteLocalRef(loader);
        if (failed("load") || !found) {
            return nullptr;
        }
        auto global = static_cast<jclass>(env_->NewGlobalRef(found));
        env_->DeleteLocalRef(found);
        return global;
    }

    JNIEnv* env_;
    jobject activity_ = nullptr;
    jclass class_ = nullptr;
};

/// The setup's dialogs, access and picker on Android.
class AndroidUi final : public SetupUi {
public:
    explicit AndroidUi(const Java& java) : java_(java) {}

    Answer ask(const Prompt& prompt, const std::string& yes,
               const std::string& no) override {
        const jmethodID id = java_.method("ask", sig_ask);
        if (!id) {
            return Answer::No;
        }
        const Strings texts(java_, {prompt.title, prompt.text, yes, no});
        const jint answer = java_.env()->CallStaticIntMethod(
            java_.type(), id, java_.activity(), texts[0], texts[1], texts[2], texts[3]);
        if (java_.failed("ask")) {
            return Answer::No;
        }
        return answer == answer_yes ? Answer::Yes : Answer::No;
    }

    void tell(const Prompt& prompt) override {
        const jmethodID id = java_.method("tell", sig_tell);
        if (!id) {
            return;
        }
        const Strings texts(java_, {prompt.title, prompt.text});
        java_.env()->CallStaticVoidMethod(java_.type(), id, java_.activity(), texts[0],
                                          texts[1]);
        java_.failed("tell");
    }

    int choose(const std::string& title, const std::vector<std::string>& items,
               const std::string& leave) override {
        JNIEnv* env = java_.env();
        const jmethodID id = java_.method("choose", sig_choose);
        jclass string_class = id ? env->FindClass("java/lang/String") : nullptr;
        if (java_.failed("String") || !string_class) {
            return left_list;
        }
        jobjectArray list = env->NewObjectArray(static_cast<jsize>(items.size()),
                                                string_class, nullptr);
        env->DeleteLocalRef(string_class);
        if (java_.failed("choose's list") || !list) {
            return left_list;
        }
        for (std::size_t i = 0; i < items.size(); ++i) {
            jstring item = java_.text(items[i]);
            env->SetObjectArrayElement(list, static_cast<jsize>(i), item);
            env->DeleteLocalRef(item);
        }

        const Strings texts(java_, {title, leave});
        const jint picked = env->CallStaticIntMethod(java_.type(), id, java_.activity(),
                                                     texts[0], list, texts[1]);
        env->DeleteLocalRef(list);
        return java_.failed("choose") ? left_list : picked;
    }

    void progress(const std::string& title, const std::string& what, int done,
                  int total) override {
        const jmethodID id = java_.method("progress", sig_progress);
        if (!id) {
            return;
        }
        const Strings texts(java_, {title, what});
        java_.env()->CallStaticVoidMethod(java_.type(), id, java_.activity(), texts[0],
                                          texts[1], static_cast<jint>(done),
                                          static_cast<jint>(total));
        java_.failed("progress");
    }

    void progress_done() override { call_void("progressDone"); }

    FolderAccess access() override {
        const jmethodID id = java_.method("access", sig_activity_int);
        if (!id) {
            return FolderAccess::Unavailable;
        }
        const jint access = java_.env()->CallStaticIntMethod(java_.type(), id,
                                                             java_.activity());
        if (java_.failed("access") || access < 0 ||
            access > static_cast<jint>(FolderAccess::Unavailable)) {
            return FolderAccess::Unavailable;
        }
        return static_cast<FolderAccess>(access);
    }

    bool request_access() override {
        return call_bool("requestAccess");
    }

    std::unique_ptr<PickedTree> pick() override {
        // The engine's SAF picker answers through SDL's main-thread queue,
        // run by SDL_PumpEvents, then FileDialogs::pump.
        retroeng::platform::FileDialogs dialogs;
        std::unique_ptr<PickedTree> picked;
        bool answered = false;
        PickedTree::pick(dialogs, PickKind::Folder,
                         [&](std::unique_ptr<PickedTree> tree) {
                             picked = std::move(tree);
                             answered = true;
                         });
        while (!answered) {
            SDL_PumpEvents();
            dialogs.pump();
            if (!answered) {
                SDL_Delay(pick_poll_ms);
            }
        }
        return picked;
    }

    bool menu_asked() {
        return call_bool("menuAsked");
    }

    void finish() { call_void("finish"); }

private:
    /// Java strings for one call, deleted after it.
    class Strings {
    public:
        Strings(const Java& java, const std::vector<std::string>& values) : java_(java) {
            for (const std::string& value : values) {
                strings_.push_back(java.text(value));
            }
        }
        ~Strings() {
            for (jstring string : strings_) {
                java_.env()->DeleteLocalRef(string);
            }
        }

        Strings(const Strings&) = delete;
        Strings& operator=(const Strings&) = delete;

        jstring operator[](std::size_t i) const { return strings_[i]; }

    private:
        const Java& java_;
        std::vector<jstring> strings_;
    };

    void call_void(const char* name) {
        const jmethodID id = java_.method(name, sig_activity_void);
        if (!id) {
            return;
        }
        java_.env()->CallStaticVoidMethod(java_.type(), id, java_.activity());
        java_.failed(name);
    }

    // false when missing or failed.
    bool call_bool(const char* name) {
        const jmethodID id = java_.method(name, sig_activity_bool);
        if (!id) {
            return false;
        }
        const jboolean value =
            java_.env()->CallStaticBooleanMethod(java_.type(), id, java_.activity());
        return !java_.failed(name) && value;
    }

    const Java& java_;
};

SetupPlaces places() {
    const char* internal = SDL_GetAndroidInternalStoragePath();
    const char* external = SDL_GetAndroidExternalStoragePath();
    SetupPlaces places;
    places.app_folder = internal ? internal : "";
    places.external = external ? external : places.app_folder;
    places.primary_root =
        storage::TreePaths::primary_root(places.external).value_or(default_primary);
    return places;
}

}  // namespace

std::optional<GameFiles> android_files() {
    const Java java;
    if (!java.ready()) {
        Log::error(log_category, "No SetupUi: the setup cannot ask");
        return std::nullopt;
    }

    // The picker's answers come through SDL's event queue.
    SDL_InitSubSystem(SDL_INIT_EVENTS);
    AndroidUi ui(java);
    const SetupMode mode = ui.menu_asked() ? SetupMode::Menu : SetupMode::Start;
    std::optional<GameFiles> files;
    try {
        files = DataSetup(ui, places()).get(mode);
    } catch (const std::exception& failure) {
        // The details go to the log (logcat), the user gets a plain message.
        Log::error(log_category, std::string("Setup failed: ") + failure.what());
        ui.tell({"Setup failed",
                 "Something went wrong. Open Setup (long-press the game's icon) "
                 "and try again."});
    }
    ui.finish();
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    return files;
}

}  // namespace skynet::app

#endif
