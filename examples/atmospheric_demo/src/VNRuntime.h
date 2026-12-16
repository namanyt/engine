#pragma once

#include "runtime/RuntimeIds.h"
#include "runtime/RuntimeMode.h"

#include "SettingsOverlay.h"
#include "StartupFlowOverlay.h"
#include "VnScript.h"

#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace engine
{
class AssetManager;

class VNRuntime final : public RuntimeMode
{
  public:
    explicit VNRuntime(
        std::filesystem::path scriptAssetPath = std::filesystem::path{"scripts/test.vnscript"},
        RuntimeId returnRuntimeId = RuntimeId::DaylightSandbox);
    ~VNRuntime() override;

    const char* name() const override;
    void prepareActivation(ActivationContext& activationContext) override;
    void activate(ActivationContext& activationContext) override;
    void deactivate(Renderer& renderer) override;
    void update(const UpdateContext& updateContext) override;
    void render(const RenderContext& renderContext) override;
    bool canRenderLoadingPreview() const override;
    void renderLoadingPreview(const RenderContext& renderContext) override;

#if defined(ENGINE_ENABLE_DEBUG_UI) && !defined(NDEBUG)
    void drawDebugUi(const DebugUiContext& debugUiContext) override;
#endif

  private:
    enum class OverlayView
    {
        None,
        Pause,
        Settings,
    };

    struct CharacterDefinition final
    {
        std::filesystem::path assetPath;
    };

    struct StagedCharacter final
    {
        std::string identifier;
        VnStageRegion stageRegion = VnStageRegion::Center;
        float xOffsetNormalized = 0.0f;
        float yOffsetNormalized = 0.0f;
        float scale = 1.0f;
    };

    struct SceneState final
    {
        std::filesystem::path backgroundAssetPath;
        std::string speakerName;
        std::string dialogueText;
        std::unordered_map<std::string, CharacterDefinition> characterDefinitions;
        std::vector<StagedCharacter> stagedCharacters;
    };

#if defined(ENGINE_ENABLE_DEBUG_UI) && !defined(NDEBUG)
    enum class DebugPlaybackMode
    {
        Interactive,
        Paused,
        Playing,
    };

    struct DebugCheckpoint final
    {
        SceneState sceneState;
        std::size_t nextInstructionIndex = 0;
        std::size_t visibleDialogueCharacterCount = 0;
        bool waitingForAdvance = false;
        bool finished = false;
        int sourceLineNumber = 0;
    };
#endif

    void resolveScriptPath();
    std::filesystem::path resolveScriptPath(const std::filesystem::path& scriptAssetPath) const;
    void resetRuntimeState();
    void rebuildVisualState();
    bool advanceRequested(const RawInputState& inputState) const;
    bool advanceHeld(const RawInputState& inputState) const;
    void executeUntilBlocked();
    void executeInstruction(const VnInstruction& instruction);
    void finalizeFadeIfComplete();
    void commitVisualState(bool useFade, float fadeDurationSeconds);
    bool updateTypewriter(float deltaSeconds, float charactersPerSecond);
    void resetTypewriter();
    void completeTypewriter();
    bool isCurrentLineFullyRevealed() const;
    std::string visibleDialogueText() const;
    float punctuationPauseSeconds(std::size_t revealedCharacterCount) const;
    void handlePauseOverlayInput(const UpdateContext& updateContext);
    StartupFlowOverlay buildSceneOverlay() const;
    StartupFlowOverlay buildDialogueOverlay() const;
    std::filesystem::path resolveTextureAssetPath(const std::filesystem::path& assetPath) const;
    float stageAnchorXNormalized(VnStageRegion stageRegion) const;
    void applyOverlayTextures(Renderer& renderer) const;
    void refreshSettingsOverlay(SettingsOverlayDirtyRegion dirtyRegions);

#if defined(ENGINE_ENABLE_DEBUG_UI) && !defined(NDEBUG)
    void normalizeDebugCheckpointState();
    bool advanceDebugCheckpoint();
    void rebuildDebugCheckpoints();
    void restoreDebugCheckpoint(std::size_t checkpointIndex);
    void syncDebugScriptSelection();
    void syncDebugCheckpointToRuntimeState();
    void prepareDebugTransportState();
    void refreshDebugScriptList();
    std::filesystem::path assetRelativeScriptPath(const std::filesystem::path& scriptPath) const;
    bool loadScriptFromAssetPath(const std::filesystem::path& scriptAssetPath,
                                 bool preserveCheckpoint);
    bool hotReloadCurrentScript(bool preserveCheckpoint);
    bool debugStepForward();
    bool debugStepBackward();
    void debugStop();
    const char* debugPlaybackModeLabel() const noexcept;
    void setDebugPlaybackMode(DebugPlaybackMode mode) noexcept;
    int debugCurrentSourceLine() const noexcept;
#endif

    std::filesystem::path m_scriptAssetPath;
    std::filesystem::path m_resolvedScriptPath;
    std::filesystem::path m_assetRootDirectory;
    RuntimeId m_returnRuntimeId = RuntimeId::DaylightSandbox;
    std::shared_ptr<AssetManager> m_assetManager;
    VnScript m_script;
    SceneState m_sceneState;
    StartupFlowOverlay m_activeOverlay;
    StartupFlowOverlay m_dialogueOverlay;
    StartupFlowOverlay m_transitionSourceOverlay;
    StartupFlowOverlay m_transitionTargetOverlay;
    StartupFlowOverlay m_pauseIdleOverlay;
    StartupFlowOverlay m_pauseResumeOverlay;
    StartupFlowOverlay m_pauseSettingsOverlay;
    StartupFlowOverlay m_pauseReturnOverlay;
    StartupFlowOverlay m_settingsOverlayBaseTexture;
    StartupFlowOverlay m_settingsOverlayContentTexture;
    SettingsOverlay m_settingsOverlay;
    std::size_t m_nextInstructionIndex = 0;
    std::size_t m_visibleDialogueCharacterCount = 0;
    float m_waitRemainingSeconds = 0.0f;
    float m_transitionElapsedSeconds = 0.0f;
    float m_transitionDurationSeconds = 0.0f;
    float m_typewriterCarrySeconds = 0.0f;
    float m_typewriterPauseRemainingSeconds = 0.0f;
    float m_autoAdvanceRemainingSeconds = 0.0f;
    bool m_advanceReleaseRequired = false;
    bool m_autoAdvanceEnabled = false;
    bool m_waitingForAdvance = false;
    bool m_dialogueDirty = false;
    bool m_sceneDirty = false;
    bool m_prepared = false;
    bool m_finished = false;
    bool m_debugSuppressOverlayBuilds = false;
    OverlayView m_overlayView = OverlayView::None;
    PauseMenuSelection m_pauseSelection = PauseMenuSelection::None;

#if defined(ENGINE_ENABLE_DEBUG_UI) && !defined(NDEBUG)
    std::vector<std::filesystem::path> m_debugAvailableScripts;
    std::vector<DebugCheckpoint> m_debugCheckpoints;
    std::array<char, 260> m_debugScriptPathBuffer{};
    std::string m_debugStatusMessage;
    DebugPlaybackMode m_debugPlaybackMode = DebugPlaybackMode::Interactive;
    std::size_t m_debugCheckpointIndex = 0;
    float m_debugAutoStepTimer = 0.0f;
    float m_debugAutoStepIntervalSeconds = 0.8f;
    bool m_debugLastOperationSucceeded = true;
    bool m_debugSuppressRuntimeTransitions = false;
#endif
};
} // namespace engine
