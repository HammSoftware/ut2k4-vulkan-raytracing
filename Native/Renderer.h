#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace utvk {
enum class Quality {Off, DLAA, Quality, Balanced, Performance};
struct Options {
    bool ao{},gi{},bloom{},trace{},depth{},rtao{},rtgi{};
    Quality resolution=Quality::Off;
    unsigned generation=0;
    bool reflections=true;
    unsigned bounces=2;
    bool volumetrics{},autoExposure{},frameGraph{},hdr{};
    bool rt() const { return rtao||rtgi; }
    void fallback() { ao|=rtao;gi|=rtgi;rtao=rtgi=false; }
    bool enabled() const { return ao||gi||bloom||depth||rt(); }
};
struct Vertex {
    float x,y,z;
    float u,v;
    uint32_t color; // RGBA8
    float lu=0,lv=0,lightScale=1,alphaRef=-1;
    // Previous local position minus current. XYZ use W/1024 model units.
    int16_t motion[4]{};
    int8_t worldNormal[4]{};
};
// A prepared range has its own local indices. Its lifetime can outlast the
// bridge's cache entry when a stream changes part way through a frame.
struct RasterMesh {
    const std::vector<Vertex> verts;
    const std::vector<uint32_t> indices;
    // Computed once per retained local mesh, independent of visibility,
    // level of detail, camera and the number of placements.
    float low[3]{},high[3]{};
    bool bounded=false;
    RasterMesh(const Vertex* v,size_t n,const uint32_t* ix,size_t count)
        :verts(v,v+n),indices(ix,ix+count){
        if(!n||!count)return;
        for(const auto& a:verts){
            const float p[]={a.x,a.y,a.z};
            for(unsigned k=0;k<3;++k){
                if(!std::isfinite(p[k]))return;
                if(&a==verts.data())low[k]=high[k]=p[k];
                else {low[k]=std::min(low[k],p[k]);high[k]=std::max(high[k],p[k]);}
            }
        }
        bounded=true;
    }
};
// An immutable list only needs one bounds scan. Both the adapter and the
// renderer check the maximum against the vertex domain of each draw.
struct TerrainIndices {
    const std::vector<uint16_t> values;
    const uint16_t largest;
    explicit TerrainIndices(std::vector<uint16_t> list)
        :values(std::move(list)),largest(values.empty()?0:*std::max_element(values.begin(),values.end())){}
};
// Extra UVs/reflection directions for compound materials. Keeping them
// separate avoids growing every world, terrain and particle vertex.
struct LayerVertex { float a[4]{}, b[4]{}, reflection[3]{}; };
struct Transform { float column[16]; };
struct RayVertex { float x,y,z; uint32_t color=0xff777777u; };
struct RayMirror {
    float normal[3], d; float lo[3], hi[3];
    enum Finish { Silver, Water, Glass };
    Finish finish=Silver;
};
struct RayUV { float u,v; uint32_t offset,shape; };
struct RayLight {
    float position[3],radius;
    float color[3],strength;
    // Outward direction and cosine of the cone half-angle. Zero for
    // ordinary lights, -1 for LE_NonIncidence, -2 for LE_Cylinder.
    // -3 stores the half extents and line spacing of a laser grid.
    // -4 identifies a light inside the Translocator pickup housing.
    float cone[4]{};
};
// Both lighting passes use the same projected source positions. Keep
// the non-ray path within Vulkan's guaranteed push constant space.
struct HealthLights {
    float projection[4]{}; // inverse focal lengths, depth scale and bias
    // Lighting/glow.glsl uses the signed radius as a tag. A beam takes
    // two consecutive slots, both in the same camera space as the pickups.
    static constexpr float linkGun=-119.5f,beam=-112.f,beamRed=-113.f,
                           beamBlue=-114.f,beamGold=-115.f,lightning=-116.f,damage=190.f,translocator=421.f;
    struct Source { float x,y,w,radius; } sources[7]{}; // NDC xy, clip W, signed UE units
    bool active() const { return sources[0].radius!=0; }
};
static_assert(sizeof(HealthLights)==128);
// The same eye-space points feed the compute pass and off-camera hits.
// Each 16x16 screen-grid entry selects entire orbits, never individual
// particles. Ground pickups use separate masks so an off-camera source
// cannot evict a beam or another pickup from the seven shared slots.
struct FireflyLights {
    static constexpr unsigned groups=64,particles=15,pickups=128;
    struct Point {float x,y,z,w;};
    uint32_t tiles[2*16*16]{};
    Point bounds[groups]{}; // xyz centre, w enclosing radius
    Point sources[groups][particles]{}; // xyz position, w intensity
    uint32_t pickupTiles[4*16*16]{};
    Point pickupSources[pickups]{}; // eye-space xyz centre, w radius
    static constexpr unsigned lamps=64;
    uint32_t lampTiles[2*16*16]{};
    Point lampSources[2*lamps]{}; // view-space origin/range and forward/outer cosine
    struct AmmoFace {Point center,normal;};
    AmmoFace ammoFaces[pickups]{}; // actual emitting patch, separate from the overhead spot
    Point pickupUp{}; // view-space world vertical, w = seconds for surface animation
    bool active() const {return bounds[0].w>0||pickupSources[0].w>0||lampSources[0].w>0;}
};
static_assert(sizeof(FireflyLights)==28688+32*FireflyLights::pickups);
enum class WeaponFinish : uint8_t { None, Metal, Reduced, Glass, Shock, ShockGlass, LightningDisplay, LightningSight,
                                    Satin, Redeemer, MineLayer, GrenadeLauncher, AVRiL, BioMetal, BioGlass, TransCore,
                                    SniperLens, ShockCell, LinkCell, RocketCell, FlakCell };
// The unlit texture and UV inside this section decide which texels emit.
// IDs shared with Lighting/ammo.glsl and the four spare RayUV width bits.
enum class AmmoMask : uint8_t { None, Shock, Link, Rocket, Flak, Bio };
enum class Finish : uint8_t { None, Wood, Tile, Metal, Glass };
enum class Emission : uint8_t { None, Lamp, Plasma, Liquid, Particle, Beam, Splat,
                               Shield, Keg, Arc, Spiral, BioTank, Damage, BeamRed, BeamBlue, BeamGold, Lightning, Jet };
// The GPU uses a boolean flame mask. Keep the CPU distinction between
// ordinary lamp envelopes (1) and level-authored lava jet anchors.
inline constexpr uint8_t jetAnchor=2;
struct RayMaterials {
    // A reduced raster index refers to a corner in the full level section.
    // Rays always use that original geometry and its unmodified UVs.
    struct Detail {
        std::vector<uint16_t> corners;
        float error{};
    };
    struct Section {
        uint32_t first,count;
        std::shared_ptr<const std::vector<RayUV>> skin;
        std::array<Detail,2> lod;
        float centre[3]{},extent[3]{};
        bool rasterOnly=false; // Preserve the original live-ray path on other maps.
    };
    std::vector<Section> sections;
    uint32_t sectionEnd{};
    size_t coordCount() const {return std::max<size_t>(coords.size(),sectionEnd);}
    static constexpr unsigned maxLights=2048;
    std::vector<uint32_t> texels;
    std::vector<RayUV> coords;
    std::vector<RayMirror> mirrors;
    // The bridge updates the six faces independently of the level BLAS.
    static constexpr unsigned skyEdge=128;
    std::vector<uint32_t> sky;
    uint64_t skyRevision=0;
    float skyEye[3]{};
    bool skyValid=false;
    Transform skyRotation{{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}};
    struct SkySource {
        virtual ~SkySource()=default;
        virtual bool start(RayMaterials&)=0;
        virtual void pose(const wchar_t* name,float x,float y,float z,int pitch,int yaw,int roll)=0;
        virtual void commit()=0;
    };
    std::shared_ptr<SkySource> skySource;
    std::vector<RayLight> lights;
    std::vector<uint8_t> flameLights; // Indexed by static light.
    std::vector<uint32_t> weaponSpots; // Indices of generated downlights.
    std::vector<uint32_t> embers; // Indices of animated hot surfaces.
    // Per-object UE2 lights must not be reintroduced as global emitters.
    std::vector<std::array<float,3>> specialLights;
};
struct RayScene {
    // Both streams are unindexed world-space triangle lists. A change to
    // level (including a map switch to the same size) increments revision.
    std::vector<RayVertex> level,transient;
    // Unchanged opaque batches share the live mask. Increment on
    // changes to any resident vertex, material, UV or batch membership.
    std::vector<RayVertex> resident;
    std::vector<RayUV> residentUV;
    uint64_t residentRevision=0;
    // Number of unchanged leading vertices (and UVs) relative to this
    // exact predecessor. Skipped frames and external callers default to a full upload.
    uint64_t residentBase=0;
    size_t residentPrefix=0;
    std::vector<RayLight> frameLights;
    float lightTime=0;
    HealthLights health;
    FireflyLights fireflies;
    bool pickupLights() const {return health.active()||fireflies.active();}
    RayMaterials surfaces;
    // Skin texels persist between frames, UVs follow the live triangle list.
    // Keep room for late FX and pickups even when several pawns have 512px skins.
    static constexpr size_t baseSkinLimit=4u<<20,playerSkinLimit=4u<<20;
    static constexpr size_t maxMaterialBytes=128u<<20;
    static_assert(baseSkinLimit+playerSkinLimit <= (1u<<24));
    std::vector<uint32_t> skinTexels;
    std::vector<RayUV> liveUV;
    // Expanded, non-persistent triangles. The renderer validates UV topology,
    // section identity and proximity before using a preceding pose.
    struct Pose {uint64_t texture,actor; uint32_t first,count;};
    std::vector<Pose> poses;
    // Translucent effects are a separate mirror-only BLAS, sharing skinTexels.
    // RayUV.offset packs the atlas offset in bits 0..23, UE BlendMode in
    // bits 24..27, pickup shell in 28..29 and 2x lighting in bit 31.
    std::vector<RayVertex> effects;
    std::vector<RayUV> effectUV;
    // Appends need no revision change. Increment on replacement, clear or
    // in-place edits so a reused GPU buffer refreshes its previous prefix.
    uint64_t skinRevision=0;
    uint64_t revision=0;
    bool terrainLoaded=false;
    Transform worldToClip{};
    Transform view{},projection{};
};
struct Draw {
    Transform current,previous; // Model-view-projection without jitter, Vulkan clip space
    uint32_t first,count;
    uint64_t texture=0,lightmap=0,target=0;
    int x=0,y=0,w=0,h=0;
    unsigned blend=0,cull=2;
    bool zWrite=true,zTest=true,clearDepth=false,ui=false;
    float depth=1;
    unsigned stencilRef=0,stencilMask=255,stencilWrite=255,stencilClear=0;
    unsigned compare=7,failOp=0,zFailOp=0,passOp=0;
    bool clearStencil=false;
    // The UE2 shader opacity input is independent of diffuse alpha.
    enum Layer : unsigned { ConstantAlpha=1, TextureAlpha=2, MaskedDiffuse=4, InvertMask=8,
                            // With no diffuse blend or layer mode, bit 3
                            // alone means the albedo also masks specular.
                            AlbedoSpecular=8, Projector=16, ModulateDecal=32, AdditiveDecal=64,
                            // One of these material modes occupies bits 7..11.
                            LayerMode=31<<7, SharedMask=1<<7, MaskedProduct=2<<7,
                            EnvBase=3<<7, EnvAdd=4<<7, EnvMask=5<<7, SharedMaskSpec=6<<7,
                            EnvAddSpec=7<<7, SharedMaskSpecAlpha=8<<7, AddSpecMask=9<<7,
                            EnvGradient=10<<7, Vial=11<<7, Crt=12<<7, LightmapBlend=13<<7,
                            DoubleDamage=14<<7, Slime=15<<7, PulsePanel=Slime|InvertMask,
                            Hyperblast=16<<7, TeamScreen=17<<7, LavaFlow=18<<7,
                            LavaRock=19<<7, LaserGrid=20<<7, RankinPane=21<<7, TwinFlow=22<<7,
                            RockSky=23<<7, IcePool=24<<7, ProjectorMask=25<<7 };
    // Geometry with an environment input or replaceable baked lighting.
    bool environment=false, relight=false, emissive=false, bakedShadow=false;
    AmmoMask ammo=AmmoMask::None;
    Finish finish=Finish::None;
    unsigned layers=0;
    uint32_t firstLayer=0;
    uint64_t specular=0;
    uint64_t opacity=0;
    // Indices are local to the vertex range [first, first+count).
    uint32_t firstIndex=0,indexCount=0;
    float depthBias=0;
    // Targets may be cleared independently of geometry, including empty
    // silhouettes. A zero-count batch is a target clear with no draw.
    bool clearColor=false;
    uint32_t clearRGBA=0;
    // UE2 has already clipped this stamp to receiver triangles. Dynamic
    // ShadowBitmapMaterial projectors still belong in the scene pass.
    bool staticProjector=false;
    // Set only when no texel can be discarded. Allows early depth/stencil
    // before ray queries even on drivers that cannot infer it from alphaRef.
    bool opaqueCoverage=false;
    enum Surface : unsigned { HalfReflection=1, VertexMask=2, HotSurface=4, GlowMask=8, DistanceFog=16,
                              ReflectGlass=32, GlassShell=64, WarmLamp=128, WeaponMetal=256,
                              GreenPlasma=512, GreenLiquid=1024, GreenParticle=2048, GreenDecal=4096,
                              BlueKeg=8192, VertexAlbedo=16384, ElectricArc=32768, BioTank=65536,
                              PaydorWindow=131072, ReflectWater=262144, RiverWater=524288,
                              FoamWater=1048576, PoolCaustics=2097152, BioAmmo=4194304,
                              MidHealth=8388608, ShallowWater=16777216,
                              QuarterReflection=33554432, LightningDisplay=67108864,
                              // A Lightning Gun display never has a metal finish.
                              SniperLens=LightningDisplay|WeaponMetal,
                              Magnifier=LightningDisplay|ReflectGlass,
                              StageLED=LightningDisplay|QuarterReflection,
                              SewerWater=134217728, Reflection67=1u<<28, Reflection20=1u<<29,
                              IceMaterial=1u<<30, TankGlass=1u<<31,
                              // Two-bit finish field. The fourth value halves the existing sheen.
                              Reflection50=Reflection67|Reflection20 };
    unsigned surface=0;
    struct Fog {
        float start{},invRange{},rgb{},blend{};
        bool operator!=(const Fog& b) const {
            return start!=b.start||invRange!=b.invRange||rgb!=b.rgb||blend!=b.blend;
        }
    } fog;
    std::shared_ptr<const RasterMesh> mesh;
    // UE2 supplies a new visible triangle list independently of the
    // persistent terrain vertex buffer. Keep its native 16-bit layout.
    std::shared_ptr<const TerrainIndices> terrainIndices;
    // Rigid terrain decorations share local geometry. Their motion,
    // lighting and distance-dependent cutoff belong to each instance.
    bool coverInstance=false;
    uint32_t coverColor=0;
    float coverAlpha=-1;

    bool sameInstanceState(const Draw& b) const {
        return mesh && mesh==b.mesh && count==b.count &&
            !terrainIndices && !b.terrainIndices && indexCount && indexCount==b.indexCount &&
            !clearDepth && !clearColor && !clearStencil && !b.clearDepth && !b.clearColor && !b.clearStencil &&
            !ui && !b.ui && !target && !b.target && !staticProjector && !b.staticProjector &&
            !layers && !b.layers && ammo==b.ammo && finish==b.finish && texture==b.texture && lightmap==b.lightmap &&
            opacity==b.opacity && specular==b.specular && surface==b.surface && !(fog!=b.fog) &&
            blend==b.blend && cull==b.cull && zWrite==b.zWrite && zTest==b.zTest && depthBias==b.depthBias &&
            environment==b.environment && relight==b.relight && bakedShadow==b.bakedShadow &&
            opaqueCoverage==b.opaqueCoverage && emissive==b.emissive && x==b.x && y==b.y && w==b.w && h==b.h &&
            compare==b.compare && failOp==b.failOp && zFailOp==b.zFailOp && passOp==b.passOp &&
            stencilRef==b.stencilRef && stencilMask==b.stencilMask && stencilWrite==b.stencilWrite;
    }
    bool joinsCover(const Draw& b) const {
        return coverInstance && b.coverInstance && sameInstanceState(b);
    }
    bool joinsRigid(const Draw& b) const {
        // A shared vertex buffer can still have *different* visibility lists.
        // Only a fully retained triangle list makes both bindings identical.
        return !coverInstance && !b.coverInstance && opaqueCoverage && !blend && zTest && zWrite &&
               !environment && ammo==AmmoMask::None && sameInstanceState(b) && !mesh->indices.empty();
    }
};
// Logical draw numbers are still used by the normal style stream. The
// larger matrix stream is dense and only covers actual instance runs.
struct InstanceRun { uint32_t first,count; };
inline uint32_t planInstances(const Draw* draws,uint32_t count,std::vector<InstanceRun>& runs){
    runs.clear();
    uint32_t packed=0;
    for(uint32_t i=0;i<count;){
        const auto& d=draws[i];
        if(!d.mesh){++i;continue;}
        uint32_t end=i+1;
        if(d.coverInstance){
            while(end<count&&d.joinsCover(draws[end]))++end;
        }else{
            while(end<count&&d.joinsRigid(draws[end]))++end;
            if(end==i+1){++i;continue;}
        }
        if(runs.empty())runs.resize(count);
        // A subpass can start or end inside a run. Retain the local offset
        // of each logical draw so that each slice can be recorded on its own.
        for(;i<end;++i)runs[i]={packed++,end-i};
    }
    return packed;
}
struct Extent { uint32_t width,height; };
enum class BlockFormat { RGBA, BC1, BC2, BC3 };
struct Stats {
    Extent render,output;
    uint32_t frames,dlssFrames,lightFrames;
    bool rayQueries;
    uint32_t presents{},swapchainBuilds{};
    uint32_t generation{},generated{};
    bool supportsQueries{};
    uint32_t queryFrames{};
    bool reflections{};
    bool rtgi{};
};
class Renderer {
    friend struct DisplayTest;
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    // The UE bridge can prepare the device while the engine loads packages.
    // Attach the actual HWND on its owner thread before the first frame.
    Renderer();
    void attach(Extent output,void* hwnd,const char* startupProfile);
    // Optional HWND is owned by the caller. Recreate on resolution change.
    Renderer(Extent output,Options settings,void* hwnd=nullptr);
    ~Renderer();
    // Upload the base texture atlas before the first frame.
    void atlas(Extent size,const uint32_t* rgba);
    void texture(uint64_t id,Extent size,const uint32_t* rgba,bool clampU,bool clampV);
    // Consecutive complete mip levels, starting at size and halving to a minimum of 1x1.
    bool supportsBC() const;
    void texture(uint64_t id,Extent size,std::vector<uint32_t> data,bool clampU,bool clampV,BlockFormat fmt=BlockFormat::RGBA);
    void target(uint64_t id,Extent size);
    void forget(uint64_t id);
    // Each batch contains a triangle list. Set cameraCut on teleports.
    void frame(const Vertex* vertices,uint32_t count,const Draw* draws,uint32_t batches,bool cameraCut=false,
               const uint32_t* indices=nullptr,uint32_t indexCount=0,const RayScene* scene=nullptr,
               const std::vector<LayerVertex>* layers=nullptr);
    Stats stats() const;
    // UTF-16 console commands from VulkanMenu, serviced between frames.
    std::string control(std::u16string_view command);
    // Synchronous RGBA8 readback for diagnostics on a headless device.
    void readback(uint32_t* rgba,uint32_t pixels);
    void readGenerated(uint32_t* rgba,uint32_t pixels);
};
}
