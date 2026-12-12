#include "JsonSupport.h"
#include "MorphRead.h"
#include "OverrideScope.h"
#include "RuntimePolicy.h"

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>

namespace {

int g_failures = 0;

void Check(bool a_condition, const char* a_message)
{
    if (!a_condition) {
        std::cerr << "FAIL: " << a_message << '\n';
        ++g_failures;
    }
}

template <class Left, class Right>
void CheckEqual(const Left& a_left, const Right& a_right, const char* a_message)
{
    if (!(a_left == a_right)) {
        std::cerr << "FAIL: " << a_message << '\n';
        ++g_failures;
    }
}

struct FakeActor {};

class FakeSkee {
public:
    float GetMorph(FakeActor*, const char*, const char*) noexcept
    {
        ++exactReads;
        return namespacedValue;
    }

    float GetBodyMorphs(FakeActor*, const char*) noexcept
    {
        ++aggregateReads;
        return aggregateValue;
    }

    float namespacedValue = 0.2F;
    float otherProviderValue = 0.5F;
    float aggregateValue = 0.7F;
    int exactReads = 0;
    int aggregateReads = 0;
};

class ThrowingSkee {
public:
    float GetMorph(FakeActor*, const char*, const char*)
    {
        throw std::runtime_error{"test failure"};
    }
};

void TestRuntimePolicy()
{
    namespace Policy = CosAdaptive::RuntimePolicy;
    for (const auto& entry : Policy::kEntries) {
        const auto decision = Policy::Classify(entry.version);
        CheckEqual(
            decision.allowLoad,
            entry.decision.allowLoad,
            "runtime table decision must come from the real classifier");
        CheckEqual(
            decision.tier,
            entry.decision.tier,
            "runtime table tier must come from the real classifier");
    }

    Check(Policy::Classify(Policy::kSE_1_5_97).allowLoad,
          "SE 1.5.97 must remain allowed");
    Check(Policy::Classify(Policy::kAE_1_6_317).allowLoad,
          "AE 1.6.317 must be a candidate");
    Check(Policy::Classify(Policy::kAE_1_6_1179).allowLoad,
          "AE 1.6.1179 must be a candidate");

    const auto epic = Policy::Classify(Policy::kEpic_1_6_678);
    Check(!epic.allowLoad, "Epic 1.6.678 must be rejected");
    CheckEqual(
        epic.tier,
        Policy::SupportTier::kRejectedEpic,
        "Epic 1.6.678 must use the explicit Epic rejection tier");

    const auto blocked = Policy::Classify(Policy::kAE_1_7_99);
    Check(!blocked.allowLoad, "1.7.99 must not load without matching SKEE evidence");
    CheckEqual(
        blocked.tier,
        Policy::SupportTier::kBlockedMissingSkeeEvidence,
        "1.7.99 must report the missing SKEE evidence tier");

    const auto candidate = Policy::Classify(Policy::kAE_1_7_104);
    Check(candidate.allowLoad, "1.7.104 must remain a candidate initialization runtime");
    CheckEqual(
        candidate.tier,
        Policy::SupportTier::kCandidateInitOnly,
        "1.7.104 must not be promoted to verified support");

    Check(!Policy::Classify(Policy::Version{1, 6, 999, 0}).allowLoad,
          "unknown 1.6.x must be rejected");
    Check(!Policy::Classify(Policy::Version{1, 7, 1, 0}).allowLoad,
          "unknown 1.7.x must be rejected");
}

void TestNamespacedMorphRead()
{
    FakeActor actor;
    FakeSkee exact;
    const auto value = CosAdaptive::MorphRead::ReadNamespacedValue(
        &exact, &actor, "NoHeel", "CosAdaptivePantyhoseMorphKey");
    Check(value.has_value(), "namespaced morph read must return a value");
    Check(std::abs(*value - 0.2F) < 0.0001F,
          "namespaced morph read must return this plugin's 0.2 value");
    CheckEqual(exact.exactReads, 1, "namespaced morph read must use GetMorph once");
    CheckEqual(exact.aggregateReads, 0, "namespaced morph read must not call GetBodyMorphs");
    Check(
        std::abs((exact.namespacedValue + exact.otherProviderValue) -
                 exact.aggregateValue) <
            0.0001F,
        "aggregate fixture must represent 0.2 plugin + 0.5 other provider = 0.7");

    FakeSkee missingProvider;
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               static_cast<FakeSkee*>(nullptr),
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "missing SKEE provider must fail safely");
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &missingProvider,
               static_cast<FakeActor*>(nullptr),
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "missing actor must fail safely");

    ThrowingSkee throwing;
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &throwing,
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "SKEE read exceptions must fail closed");

    FakeSkee nonFinite;
    nonFinite.namespacedValue = std::numeric_limits<float>::quiet_NaN();
    Check(!CosAdaptive::MorphRead::ReadNamespacedValue(
               &nonFinite,
               &actor,
               "NoHeel",
               "CosAdaptivePantyhoseMorphKey")
               .has_value(),
          "non-finite SKEE values must fail safely");
}

void TestOverrideScopes()
{
    namespace Scope = CosAdaptive::OverrideScope;
    std::unordered_map<std::string, float> records;
    records.emplace(*Scope::MakeScopedKey("profile-a", "plugin.esp|000ABC"), 0.2F);
    records.emplace(*Scope::MakeScopedKey("profile-b", "plugin.esp|000ABC"), 0.5F);
    records.emplace(*Scope::MakeScopedKey("profile-a", "plugin.esp|000DEF"), 0.8F);

    const auto* aX = Scope::Find(records, "profile-a", "plugin.esp|000ABC");
    const auto* bX = Scope::Find(records, "profile-b", "plugin.esp|000ABC");
    const auto* aY = Scope::Find(records, "profile-a", "plugin.esp|000DEF");
    Check(aX != nullptr && std::abs(*aX - 0.2F) < 0.0001F,
          "profile A + shoe X must resolve its own override");
    Check(bX != nullptr && std::abs(*bX - 0.5F) < 0.0001F,
          "profile B + shoe X must not reuse profile A");
    Check(aY != nullptr && std::abs(*aY - 0.8F) < 0.0001F,
          "profile A + shoe Y must remain independent");
    Check(Scope::Find(records, "profile-c", "plugin.esp|000ABC") == nullptr,
          "unknown profile must not resolve another profile's shoe override");
    Check(Scope::Find(records, "", "plugin.esp|000ABC") == nullptr,
          "legacy override without profileId must not resolve into any profile");
    Check(!Scope::IsValidProfileId(""),
          "empty profileId must be classified as legacy/invalid");
    Check(!Scope::IsValidProfileId("../profile-a"),
          "invalid profileId must be classified as legacy/invalid");
    Check(!Scope::MakeScopedKey("", "plugin.esp|000ABC").has_value(),
          "legacy override must not produce an applicable scoped key");
}

class TempDirectory {
public:
    TempDirectory()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        m_path = std::filesystem::temp_directory_path() /
                 ("cos-adaptive-safety-" + std::to_string(stamp));
        std::filesystem::create_directories(m_path);
    }

    ~TempDirectory()
    {
        std::error_code error;
        const auto tempRoot = std::filesystem::temp_directory_path();
        const auto resolved = std::filesystem::weakly_canonical(m_path, error);
        if (!error && resolved.string().starts_with(tempRoot.string())) {
            std::filesystem::remove_all(resolved, error);
        }
    }

    [[nodiscard]] auto Path() const -> const std::filesystem::path&
    {
        return m_path;
    }

private:
    std::filesystem::path m_path;
};

void Write(const std::filesystem::path& a_path, std::string_view a_content)
{
    std::ofstream output{a_path, std::ios::binary | std::ios::trunc};
    output << a_content;
}

void TestJsonSafety()
{
    std::string error;
    const auto wrongTypes = CosAdaptive::JsonSupport::Parse(
        R"({"schemaVersion":"two","name":17,"enabled":"yes","value":"0.2"})",
        error);
    Check(wrongTypes.has_value(), "valid JSON with wrong field types must parse");
    if (wrongTypes.has_value()) {
        CheckEqual(
            CosAdaptive::JsonSupport::IntOr(*wrongTypes, "schemaVersion", 7),
            7,
            "wrong integer type must use the safe default");
        CheckEqual(
            CosAdaptive::JsonSupport::StringOr(*wrongTypes, "name", "fallback"),
            std::string{"fallback"},
            "wrong string type must use the safe default");
        CheckEqual(
            CosAdaptive::JsonSupport::BoolOr(*wrongTypes, "enabled", false),
            false,
            "wrong boolean type must use the safe default");
        Check(
            std::abs(CosAdaptive::JsonSupport::FloatOr(*wrongTypes, "value", 0.25F) -
                     0.25F) <
                0.0001F,
            "wrong number type must use the safe default");
    }

    error.clear();
    Check(!CosAdaptive::JsonSupport::Parse("{broken", error).has_value(),
          "malformed JSON must return no document");
    Check(!error.empty(), "malformed JSON must report a parse error");

    TempDirectory temp;
    const auto primary = temp.Path() / "overrides.json";
    const auto backup = temp.Path() / "overrides.json.bak";
    Write(primary, "{broken");
    Write(backup, R"({"schemaVersion":2,"shoes":[]})");
    const auto recovered =
        CosAdaptive::JsonSupport::LoadFileWithBackup(primary, backup);
    CheckEqual(
        recovered.status,
        CosAdaptive::JsonSupport::FileLoadResult::Status::kBackupLoaded,
        "invalid primary JSON must recover from a valid backup");
    CheckEqual(
        CosAdaptive::JsonSupport::IntOr(recovered.value, "schemaVersion", 0),
        2,
        "backup recovery must preserve the validated JSON value");

    Write(primary, "{broken");
    Write(backup, "[also broken");
    const auto failed =
        CosAdaptive::JsonSupport::LoadFileWithBackup(primary, backup);
    CheckEqual(
        failed.status,
        CosAdaptive::JsonSupport::FileLoadResult::Status::kFailed,
        "invalid primary and backup must fail rather than masquerade as empty data");
    Check(!failed.primaryError.empty() && !failed.backupError.empty(),
          "both-file failure must report both parse errors");
}

}  // namespace

int main()
{
    TestRuntimePolicy();
    TestNamespacedMorphRead();
    TestOverrideScopes();
    TestJsonSafety();

    if (g_failures != 0) {
        std::cerr << g_failures << " safety contract test(s) failed\n";
        return 1;
    }
    std::cout << "All native safety contract tests passed\n";
    return 0;
}
