#pragma once

#if defined(ENABLE_DX11) || defined(ENABLE_DX12)

#ifdef __cplusplus
#include "../interpreter.h"
#include <cstdint>
#include <string>
#include "gfx_rendering_api.h"
#include "d3d11.h"
#include "d3dcompiler.h"

namespace Fast {

struct PerFrameCB {
    uint32_t noise_frame;
    float noise_scale;
    uint32_t padding[2]; // constant buffers must be multiples of 16 bytes in size
};

struct PerDrawCB {
    struct Texture {
        uint32_t width;
        uint32_t height;
        uint32_t linear_filtering;
        uint32_t flags; // 1 = cut-out art with crisp alpha edges (UI sharp shaders)
    } mTextures[SHADER_MAX_TEXTURES];
};

struct PerPrimDepthCB {
    float prim_depth;
    float _pad[3]; // 16-byte CB alignment
};

struct Coord {
    int x, y;
};

struct TextureData {
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> resource_view;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> sampler_state;
    uint32_t width;
    uint32_t height;
    bool linear_filtering;
    uint8_t modern_class = 0; // modern renderer material class (ModernTextureClass)
    uint8_t hd_scale = 1; // redrawn picture: how many times larger than the original
    bool crisp_alpha = false; // mostly fully transparent / fully opaque texels (logos, icons, cut-out art)
};

struct FramebufferDX11 {
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> render_target_view;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depth_stencil_view;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depth_stencil_srv;
    uint32_t texture_id;
    bool has_depth_buffer;
    uint32_t msaa_level;
};

struct ShaderProgramD3D11 {
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vertex_shader;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> pixel_shader;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> input_layout;
    Microsoft::WRL::ComPtr<ID3D11BlendState> blend_state;

    uint64_t shader_id0;
    uint64_t shader_id1;
    uint8_t numInputs;
    uint8_t numFloats;
    bool usedTextures[SHADER_MAX_TEXTURES];
};

class GfxWindowBackendDXGI;

class GfxRenderingAPIDX11 final : public GfxRenderingAPI {
  public:
    GfxRenderingAPIDX11() = default;
    ~GfxRenderingAPIDX11() override;
    GfxRenderingAPIDX11(GfxWindowBackendDXGI* backend);
    const char* GetName() override;
    int GetMaxTextureSize() override;
    GfxClipParameters GetClipParameters() override;
    void UnloadShader(struct ShaderProgram* oldPrg) override;
    void LoadShader(struct ShaderProgram* newPrg) override;
    struct ShaderProgram* CreateAndLoadNewShader(uint64_t shaderId0, uint64_t shaderId1) override;
    struct ShaderProgram* LookupShader(uint64_t shaderId0, uint64_t shaderId1) override;
    void ShaderGetInfo(struct ShaderProgram* prg, uint8_t* numInputs, bool usedTextures[2]) override;
    void ClearShaderCache() override;
    uint32_t NewTexture() override;
    void SelectTexture(int tile, uint32_t textureId) override;
    void UploadTexture(const uint8_t* rgba32Buf, uint32_t width, uint32_t height) override;
    void UploadTextureHd(const uint8_t* rgba, uint32_t width, uint32_t height, const uint8_t* original,
                         uint32_t originalWidth, uint32_t originalHeight) override;
    void SetSamplerParameters(int sampler, bool linear_filter, uint32_t cms, uint32_t cmt) override;
    void SetDepthTestAndMask(bool depth_test, bool z_upd) override;
    void SetCurrentPrimDepth(float depth) override;
    void SetZmodeDecal(bool decal) override;
    void SetViewport(int x, int y, int width, int height) override;
    void SetScissor(int x, int y, int width, int height) override;
    void SetUseAlpha(bool useAlpha) override;
    void DrawTriangles(float buf_vbo[], size_t buf_vbo_len, size_t buf_vbo_num_tris) override;
    void Init() override;
    void OnResize() override;
    void StartFrame() override;
    void EndFrame() override;
    void FinishRender() override;
    int CreateFramebuffer() override;
    void UpdateFramebufferParameters(int fb_id, uint32_t width, uint32_t height, uint32_t msaa_level,
                                     bool opengl_invertY, bool render_target, bool has_depth_buffer,
                                     bool can_extract_depth) override;
    void StartDrawToFramebuffer(int fbId, float noiseScale) override;
    void CopyFramebuffer(int fbDstId, int fbSrcId, int srcX0, int srcY0, int srcX1, int srcY1, int dstX0, int dstY0,
                         int dstX1, int dstY1) override;
    void ClearFramebuffer(bool color, bool depth) override;
    void ReadFramebufferToCPU(int fbId, uint32_t width, uint32_t height, uint16_t* rgba16Buf) override;
    void ResolveMSAAColorBuffer(int fbIdTarger, int fbIdSrc) override;
    std::unordered_map<std::pair<float, float>, uint16_t, hash_pair_ff>
    GetPixelDepth(int fb_id, const std::set<std::pair<float, float>>& coordinates) override;
    void* GetFramebufferTextureId(int fbId) override;
    void SelectTextureFb(int fbId) override;
    void DeleteTexture(uint32_t texId) override;
    void SetTextureFilter(FilteringMode mode) override;
    FilteringMode GetTextureFilter() override;
    void SetSrgbMode() override;
    ImTextureID GetTextureById(int id) override;

    // Modern renderer (gfx_direct3d11_modern.cpp)
    bool ModernSupported() override;
    void ModernBeginWorld(const ModernSceneParams& params, const float* casters, size_t numCasters,
                          const ModernCutouts& cutouts) override;
    void ModernEndWorld(const ModernSceneParams& params, const ModernViewInfo& view) override;
    void ModernOpaqueEnd(const ModernSceneParams& params, const ModernViewInfo& view, const float* foliage,
                         size_t numFoliage) override;
    void ModernSetView(const ModernSceneParams& params, const ModernViewInfo& view) override;
    uint8_t ModernTextureClass(uint32_t textureId) override;
    void ModernSetGround(const float* vertices, size_t numTriangles) override;
    bool ModernSetTextureQuality(int quality) override;

    PFN_D3D11_CREATE_DEVICE mDX11CreateDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> mContext;
    Microsoft::WRL::ComPtr<ID3D11Device> mDevice;
    GfxWindowBackendDXGI* mWindowBackend = nullptr;
    D3D_FEATURE_LEVEL mFeatureLevel;

  private:
    void CreateDepthStencilObjects(uint32_t width, uint32_t height, uint32_t msaa_count, ID3D11DepthStencilView** view,
                                   ID3D11ShaderResourceView** srv);

    HMODULE mDX11Module;

    HMODULE mCompilerModule;
    pD3DCompile mD3dCompile;
    // Compiles a shader, or takes it from those compiled the other times the game was played
    HRESULT CompileShader(const char* source, size_t length, const D3D_SHADER_MACRO* macros, const char* entry,
                          const char* target, UINT flags, ID3DBlob** out, ID3DBlob** errors);

    uint32_t mMsaaNumQualityLevels[D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT];

    Microsoft::WRL::ComPtr<ID3D11RasterizerState> mRasterizerState;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mDepthStencilState;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mVertexBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mPerFrameCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mPerDrawCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mPerPrimDepthCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mCoordBuffer;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mCoordBufferSrv;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mDepthValueOutputBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mDepthValueOutputBufferCopy;
    Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> mDepthValueOutputUav;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> mComputeShader;
    Microsoft::WRL::ComPtr<ID3D11ComputeShader> mComputeShaderMsaa;
    Microsoft::WRL::ComPtr<ID3DBlob> mComputeShaderMsaaBlob;
    size_t mCoordBufferSize;

#if DEBUG_D3D
    Microsoft::WRL::ComPtr<ID3D11Debug> debug;
#endif

    PerFrameCB mPerFrameCbData;
    PerDrawCB mPerDrawCbData;
    PerPrimDepthCB mPerPrimDepthCbData;

    // Full 64-bit option word: bits above 32 carry SHADER_OPT_MODERN (fast/modern_render.h)
    std::map<std::pair<uint64_t, uint64_t>, struct ShaderProgramD3D11> mShaderProgramPool;

    std::vector<struct TextureData> mTextures;
    // Original of the redrawn picture being uploaded: the material hints are read from it
    const uint8_t* mHdOriginal = nullptr;
    uint32_t mHdOriginalWidth = 0;
    uint32_t mHdOriginalHeight = 0;
    int mCurrentTile;
    uint32_t mCurrentTextureIds[SHADER_MAX_TEXTURES] = {};

    std::vector<FramebufferDX11> mFrameBuffers;

    // Current state

    struct ShaderProgramD3D11* mShaderProgram;

    int32_t mRenderTargetHeight;
    int mCurrentFramebuffer;
    FilteringMode mCurrentFilterMode = FILTER_NONE;

    // Previous states (to prevent setting states needlessly)

    struct ShaderProgramD3D11* mLastShaderProgram = nullptr;
    uint32_t mLastVertexBufferStride = 0;
    Microsoft::WRL::ComPtr<ID3D11BlendState> mLastBlendState = nullptr;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mLastResourceViews[SHADER_MAX_TEXTURES] = { nullptr, nullptr };
    Microsoft::WRL::ComPtr<ID3D11SamplerState> mLastSamplerStates[SHADER_MAX_TEXTURES] = { nullptr, nullptr };

    D3D_PRIMITIVE_TOPOLOGY mLastPrimitaveTopology = D3D_PRIMITIVE_TOPOLOGY_UNDEFINED;

    // Cached staging texture for ReadFramebufferToCPU — avoids CreateTexture2D/Release per frame
    Microsoft::WRL::ComPtr<ID3D11Texture2D> mReadbackStaging;
    uint32_t mReadbackStagingW = 0;
    uint32_t mReadbackStagingH = 0;

    // Modern renderer
    struct ModernTarget {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11RenderTargetView> rtv;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
        uint32_t width = 0;
        uint32_t height = 0;
    };
    bool ModernInit();
    Microsoft::WRL::ComPtr<ID3DBlob> ModernCompile(const char* source, const char* entry, const char* target,
                                                   bool msaa);
    void ModernEnsureTarget(ModernTarget& target, uint32_t width, uint32_t height, DXGI_FORMAT format);
    void ModernUpdateBuffer(ID3D11Buffer* buffer, const void* data, size_t size);
    void ModernResetStateCache();
    void ModernRestoreTarget();
    void ModernFullscreenPass(ID3D11PixelShader* ps, ModernTarget* target, ID3D11BlendState* blend);
    void ModernDrawSky(const ModernSceneParams& params);
    void ModernCopyScene(bool withDepth);
    FilteringMode EffectiveFilterMode() const;

    bool mModernInitDone = false;
    bool mModernReady = false;
    int mModernTextureQuality = 0;
    std::vector<uint8_t> mModernMipBuffer;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernWorldCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernShadowCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernPostCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernPassCb;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> mModernShadowTex;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> mModernShadowDsv;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mModernShadowSrv;
    uint32_t mModernShadowSize = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernShadowVb;
    size_t mModernShadowVbVertices = 0;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernShadowVs;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> mModernShadowLayout;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernCutoutVb;
    size_t mModernCutoutVbVertices = 0;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernCutoutVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernCutoutPs;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> mModernCutoutLayout;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernFullscreenVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernAoPs[2];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernAoBlurPs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernPrefilterPs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernDownPs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernUpPs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernCompositePs[2];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernReflectPs[2];
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> mModernShadowRs;
    Microsoft::WRL::ComPtr<ID3D11RasterizerState> mModernPostRs;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mModernShadowDss;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mModernPostDss;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> mModernShadowSampler;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> mModernLinearClamp;
    Microsoft::WRL::ComPtr<ID3D11SamplerState> mModernPointClamp;
    Microsoft::WRL::ComPtr<ID3D11BlendState> mModernBlendOpaque;
    Microsoft::WRL::ComPtr<ID3D11BlendState> mModernBlendAdd;
    ModernTarget mModernScene;
    ModernTarget mModernAo[2];
    ModernTarget mModernBloom[5];
    ModernTarget mModernReflect;
    // Procedural sky
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernSkyPs;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernSkyCb;
    // Procedural grass: top-down map of the ground around the camera, then instanced blades
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernGroundVb;
    UINT mModernGroundVertices = 0;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernGrassCb;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernMapVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernMapPs;
    Microsoft::WRL::ComPtr<ID3D11InputLayout> mModernMapLayout;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernGrassVs[2];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernGrassPs;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mModernDepthWriteDss;
    ModernTarget mModernMap;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> mModernMapDepth;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> mModernMapDsv;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> mModernDepthCopy;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mModernDepthCopySrv;
    // Foliage: view constants for wind sway in the world vertex shaders, leaves on tree crowns
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernViewCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernLeafCb;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernLeafTris;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> mModernLeafTrisSrv;
    size_t mModernLeafTrisCapacity = 0;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernLeafVs[2];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernLeafPs;
    // Atmosphere: light shafts, eye adaptation, fill beside pre-rendered backgrounds, floating dust
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernShaftsPs[2];
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernExposurePs;
    ModernTarget mModernBlur[5];
    ModernTarget mModernShafts;
    ModernTarget mModernExposure[2];
    int mModernExposureIndex = 0;
    float mModernExposureTime = -1.0f;
    Microsoft::WRL::ComPtr<ID3D11Buffer> mModernDustCb;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> mModernDustVs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> mModernDustPs;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> mModernDepthTestDss;
};

std::string gfx_direct3d_common_build_shader(size_t& numFloats, const CCFeatures& cc_features,
                                             bool include_root_signature, bool three_point_filtering, bool use_srgb);
} // namespace Fast
#endif
#endif
