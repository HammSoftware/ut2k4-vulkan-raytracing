// SPDX-License-Identifier: MPL-2.0
// Common UE2 combiner graphs that need independent coordinate streams.
// Material translation has already evaluated TexPanner, TexOscillator,
// TexRotator and TexScaler at the current level time.
struct SurfaceLayers {
    using Draw=utvk::Draw;
    const TexStageDesc *a=nullptr,*b=nullptr,*opacity=nullptr,*env=nullptr,*highlight=nullptr;
    const Color4f* pulse=nullptr;
    Color4f add{};
    bool emissive=false;

    void oasis(const MaterialDesc& m,Draw& d){
        // FaceWaterOSC animates the diffuse image. FaceWaterMaskScaler
        // describes the fixed shoreline on the second texture stage.
        if(m.mode==MaterialMode::Shader&&d.layers==Draw::TextureAlpha&&
           m.stages[0].isValid&&m.stages[1].isValid&&
           m.stages[1].texCacheId==d.opacity&&!m.stages[1].isCubemap){
            a=b=&m.stages[0];
            opacity=&m.stages[1];
            d.layers|=Draw::SharedMask;
        }
    }

    void bind(const MaterialDesc& m, Draw& d, bool crt=false, bool bakedFloor=false, bool hull=false) {
        const auto stage=[&](int i)->const TexStageDesc* {
            return i>=0&&i<int(kMaxTexStages)&&m.stages[i].isValid?&m.stages[i]:nullptr;
        };
        const auto node=[&](int ref)->const CombineNode* {
            int i=ref-kExprNodeBase;
            return i>=0&&i<m.numCombineNodes?&m.combineNodes[i]:nullptr;
        };
        const auto* base=stage(0);
        if(!base) {
            // Some foliage shaders supply only self-illumination and
            // opacity. The fallback bitmap already contains their full RGB.
            const auto* glow=stage(4);
            if(m.mode==MaterialMode::Shader&&glow&&!glow->isCubemap&&
               (m.legacySlotMask&16)&&glow->texCacheId==d.texture&&
               !stage(5)&&!m.stages[5].hasConstColor&&m.selfIllumMaskExpr<0)
                emissive=true;
            if(emissive&&m.emissiveOverride&&m.modulateSpecular2X&&m.legacySlotMask==20&&
               stage(2)&&stage(2)->isCubemap&&stage(2)->coordSource==10&&
               !d.ui&&!d.target&&!d.blend&&!d.layers){
                env=stage(2);
                d.specular=env->texCacheId;
                d.layers=Draw::RockSky;
            }
            return;
        }
        if(base->isCubemap&&base->texCacheId==d.texture) {
            env=base;
            d.layers|=Draw::EnvBase;
            emissive=m.stages[4].isValid&&m.stages[4].texCacheId==base->texCacheId;
            return;
        }
        // Independent oscillator and panner on Insidious' molten surface.
        if(m.emissiveOverride&&m.emissiveScale>1.f&&m.mode==MaterialMode::Combiner&&
           m.combineOp==CombineOp::AlphaBlendWithMask&&!m.numCombineNodes&&!d.blend&&
           !d.ui&&!d.target&&!d.layers&&!base->isCubemap&&stage(1)&&!stage(1)->isCubemap){
            a=b=stage(1);
            d.opacity=a->texCacheId;
            d.layers=Draw::TwinFlow;
            emissive=true;
            return;
        }
        // DM-Gael cf_FinalGrid. The red laser lines multiply the opacity
        // of a separate noise panner. Keep AlphaRef and the screen blend.
        if(m.mode==MaterialMode::Combiner&&!m.numCombineNodes&&m.combineOp==CombineOp::AlphaBlendWithMask&&
           m.alphaOp==AlphaOp::Multiply&&m.alphaTest&&m.alphaRef==67&&m.twoSided&&!m.invertMask&&
           !d.ui&&!d.target&&!d.layers&&!d.zWrite&&d.zTest&&d.blend==unsigned(BlendMode::Translucent)&&
           !base->isCubemap&&base->texCacheId==d.texture&&stage(1)&&!stage(1)->isCubemap&&
           stage(1)->texCacheId!=d.texture&&stage(2)&&stage(2)->texCacheId==d.texture){
            a=b=stage(1);
            d.opacity=a->texCacheId;
            d.lightmap=0;
            d.layers=Draw::LaserGrid;
            emissive=true;
            return;
        }
        // Bastien_02: both the terrain and the translucent crest use
        // RockPan * (PanLava * FadeColor) with two 4x combiner stages.
        // The rock also appears as a static, scaled copy on the terrain.
        if(m.numCombineNodes>=2&&!d.ui&&!d.target&&!d.layers&&!d.opacity&&d.zTest&&
           base->texCacheId==d.texture&&!base->isCubemap&&
           (m.mode==MaterialMode::Shader||m.mode==MaterialMode::Combiner)){
            const auto* root=node(m.mode==MaterialMode::Shader?m.diffuseExprRef:m.combinerExprRef);
            const bool terrain=root&&root->op==CombineOp::AlphaBlendWithMask&&!root->invertMask&&
                root->mask==kExprVertexColor&&stage(root->arg2)==base&&!d.blend;
            const bool fade=root&&root->op==CombineOp::UseMat1&&root->alphaOp==AlphaOp::UseAlphaMat2&&
                root->arg2==kExprVertexColor&&d.blend==unsigned(BlendMode::AlphaBlend);
            const auto* crust=terrain?node(root->arg1):nullptr;
            const auto* molten=crust?node(crust->arg1):fade?node(root->arg1):root;
            const auto* lava=molten?node(molten->arg2):nullptr;
            const auto product=[](const CombineNode* n){
                return n&&n->op==CombineOp::Multiply&&n->modulate4X&&n->alphaOp==AlphaOp::Add;
            };
            if(product(molten)&&product(lava)&&lava->arg2>=kExprConstBase&&
               lava->arg2<kExprConstBase+int(kMaxExtraConstColors)){
                const auto* rock=stage(molten->arg1);
                const auto* wet=stage(lava->arg1);
                if(rock&&rock->texCacheId==d.texture&&!rock->isCubemap&&wet&&!wet->isCubemap&&
                   wet->texCacheId!=d.texture&&(!terrain||(crust&&crust->op==CombineOp::AlphaBlendWithMask&&
                   !crust->invertMask&&stage(crust->arg2)==rock&&stage(crust->mask)&&!stage(crust->mask)->isCubemap))){
                    a=wet;b=rock;
                    pulse=&m.extraConstColors[lava->arg2-kExprConstBase];
                    d.opacity=wet->texCacheId;
                    if(terrain){
                        opacity=stage(crust->mask);
                        d.specular=opacity->texCacheId;
                        d.surface|=Draw::VertexMask;
                        d.layers=Draw::LavaRock;
                    }else{
                        if(fade)d.surface|=Draw::VertexMask;
                        d.lightmap=0;
                        d.layers=Draw::LavaFlow;
                        emissive=true;
                    }
                    return;
                }
            }
        }
        // dom-goose.fadefinalblend feathers Lostfaith's gravel path.
        // The UV1 bitmap is white with a graded alpha, not the gravel.
        // Preserve that alpha and sample the matching sand on UV0.
        if(m.mode==MaterialMode::Combiner&&!m.numCombineNodes&&m.combineOp==CombineOp::Multiply&&
           !m.modulate2X&&!m.modulate4X&&m.alphaTest&&!d.zWrite&&d.zTest&&
           d.blend==unsigned(BlendMode::AlphaBlend)&&!d.ui&&!d.target&&!d.layers&&!d.lightmap&&
           base->coordSource==1&&!base->isCubemap&&base->texCacheId==d.texture&&
           stage(1)&&stage(1)->coordSource==0&&!stage(1)->isCubemap&&!stage(2)){
            a=b=stage(1);
            d.lightmap=a->texCacheId;
            d.layers=Draw::LightmapBlend;
            return;
        }
        if(bakedFloor&&m.numCombineNodes<=1&&!d.ui&&!d.target&&!d.blend&&!d.layers&&!d.lightmap&&
           !m.alphaTest&&d.zWrite&&d.texture==base->texCacheId){
            // Face3's paving and gold trim have a single tiled texture
            // under the baked lighting, without the sand blend mask.
            const auto* product=node(m.mode==MaterialMode::Shader?m.diffuseExprRef:m.combinerExprRef);
            const TexStageDesc* tile=nullptr;
            if(product&&product->op==CombineOp::Multiply&&stage(product->arg1)==base&&
               product->mask<0&&!product->modulate2X&&!product->modulate4X)tile=stage(product->arg2);
            if(!m.numCombineNodes&&m.mode==MaterialMode::Combiner&&m.combineOp==CombineOp::Multiply&&
               !m.modulate2X&&!m.modulate4X&&!stage(2))tile=stage(1);
            if(tile&&!tile->isCubemap&&!tile->projected&&tile->coordSource<=7&&tile!=base){
                a=b=tile;
                d.lightmap=tile->texCacheId;
                d.layers=Draw::LightmapBlend;
                return;
            }
        }
        if(m.mode==MaterialMode::Combiner&&m.numCombineNodes==2&&!d.ui&&!d.target&&!d.blend&&
           !d.layers&&!d.lightmap&&!m.alphaTest&&d.zWrite&&d.texture==base->texCacheId){
            // CTF-Face3 uses a baked brightness texture over two ground
            // bitmaps. The alpha mask and lightmap have separate TexScalers.
            const auto* product=node(m.combinerExprRef);
            if(!product||product->op!=CombineOp::Multiply||product->alphaOp!=AlphaOp::Multiply||
               product->modulate2X||product->modulate4X||product->mask>=0||
               stage(product->arg1)!=base||base->isCubemap)return;
            const auto* mix=node(product->arg2);
            if(!mix||mix->op!=CombineOp::AlphaBlendWithMask||mix->modulate2X||mix->modulate4X)return;
            for(int ref:{mix->arg1,mix->arg2,mix->mask}){
                const auto* tex=stage(ref);
                if(!tex||tex==base||tex->isCubemap||tex->projected||tex->coordSource>7)return;
            }
            a=stage(mix->arg1);b=stage(mix->arg2);opacity=stage(mix->mask);
            d.lightmap=a->texCacheId;d.opacity=b->texCacheId;d.specular=opacity->texCacheId;
            d.layers=Draw::LightmapBlend|Draw::MaskedDiffuse;
            if(mix->invertMask)d.layers|=Draw::InvertMask;
            return;
        }
        if(m.mode!=MaterialMode::Shader||base->isCubemap||base->texCacheId!=d.texture)return;
        // Brushed ductwork, corrugated sheet and similar UE2 shaders
        // store reflectance in the diffuse bitmap's alpha. They do not
        // have a separate mirror layer. Leave held skins and glass alone.
        if(!d.ui&&!d.target&&!d.blend&&!d.layers&&!m.alphaTest&&!m.unlit&&
           (m.legacySlotMask&12)==12&&m.diffuseExprRef<0&&m.specMaskExpr<0&&
           stage(2)&&stage(2)->isCubemap&&stage(3)&&!stage(3)->isCubemap&&
           stage(3)->texCacheId==d.texture&&!stage(4)){
            d.layers=Draw::AlbedoSpecular;
            return;
        }
        // A self-lit copy of diffuse is common on sky rings and lava
        // edges. Expression operands can borrow slot 4, so check ownership.
        if((m.legacySlotMask&16)&&stage(4)&&stage(4)->texCacheId==base->texCacheId&&
           !((m.legacySlotMask&32)&&(stage(5)||m.stages[5].hasConstColor))&&
           m.selfIllumMaskExpr<0&&m.selfIllumExprRef<0&&m.diffuseExprRef<0){
            emissive=true;
            // PickupSkins.ShieldShader uses the same camera-space 2D
            // TexEnvMap for diffuse and emission. Its glass and panning
            // energy band are separate, blended mesh sections.
            if(base->coordSource==11&&stage(4)->coordSource==11&&
               !d.ui&&!d.target&&!d.blend&&!stage(1)&&!stage(2)&&!stage(3)){
                env=base;
                d.environment=true;
                d.layers|=Draw::EnvGradient;
                d.lightmap=0;
            }
        }
        const auto* r=node(m.diffuseExprRef);
        // AWGlobal.SlimeShader uses GreenSlime1.a for both masks. The
        // shimmer and the oscillating emission sample GreenSlime2 at
        // different coordinates. Preserve the BSP lightmap and the fluid
        // sheet's modulated blend instead of lighting the emission twice.
        if(!r&&!d.ui&&!d.target&&!d.layers&&!d.opacity&&m.twoSided&&
           (m.legacySlotMask&60)==60&&!stage(1)&&stage(2)&&stage(3)&&stage(4)&&stage(5)&&
           !stage(2)->isCubemap&&!stage(4)->isCubemap&&stage(2)->coordSource>=10&&
           stage(2)->texCacheId==stage(4)->texCacheId&&stage(4)->texCacheId!=d.texture&&
           stage(3)->texCacheId==d.texture&&stage(5)->texCacheId==d.texture&&
           !m.performLightingOnSpecular&&!m.modulateSpecular2X&&
           (d.blend==unsigned(BlendMode::Overwrite)||d.blend==unsigned(BlendMode::Modulate))){
            a=b=stage(4);
            env=stage(2);
            d.opacity=a->texCacheId;
            d.layers=Draw::Slime;
            return;
        }
        if(!r)return;
        const auto* left=stage(r->arg1);
        const auto* right=stage(r->arg2);
        const auto* mask=stage(r->mask);
        // DespTech's hull tiles bas43CS and cp_rustwalltech2D at
        // different scales. Two independent full-mesh alpha maps
        // select the painted metal and the polished parts respectively.
        if(hull&&r->op==CombineOp::AlphaBlendWithMask&&left==base&&right&&mask&&
           !right->isCubemap&&!mask->isCubemap&&right!=base&&mask!=base&&mask!=right&&
           (m.legacySlotMask&12)==12&&stage(2)&&stage(2)->isCubemap&&
           stage(3)&&!stage(3)->isCubemap&&stage(3)!=mask&&m.specMaskExpr<0&&
           !d.ui&&!d.target&&!d.blend&&!d.layers&&!d.opacity&&!d.lightmap&&d.zWrite&&!m.alphaTest){
            a=right;b=mask;opacity=stage(3);
            d.lightmap=a->texCacheId;d.opacity=b->texCacheId;d.specular=opacity->texCacheId;
            d.environment=true;
            d.layers=Draw::Hyperblast;
            if(r->invertMask)d.layers|=Draw::InvertMask;
            return;
        }
        if(m.emissiveOverride&&r->op==CombineOp::Add&&left==base&&right&&!right->isCubemap&&
           m.diffuseExprRef==m.selfIllumExprRef&&!d.ui&&!d.target&&!d.blend&&!d.layers&&!d.opacity){
            // BlueScreenS / RedScreenS. Resolve the current team symbol
            // every draw, even when both teams share one monitor mesh.
            a=b=right;
            d.opacity=right->texCacheId;
            d.layers=Draw::TeamScreen;
            emissive=true;
            return;
        }
        // Hall06CS_redS / Hall06CS_BlueS. The scrolling light is the
        // FIRST input of AddWithMaskMod. Drawing only it turns the entire
        // wall recess black between pulses. All three shader expressions
        // reuse the same masked sum, including the alpha from the panel.
        if(r->op==CombineOp::AddWithMaskMod&&left==base&&right&&right==mask&&
           !right->isCubemap&&right->texCacheId!=d.texture&&!r->invertMask&&
           m.diffuseExprRef==m.selfIllumExprRef&&m.diffuseExprRef==m.selfIllumMaskExpr&&
           !d.ui&&!d.target&&!d.layers&&!d.opacity&&!d.blend){
            a=b=right;
            d.opacity=a->texCacheId;
            d.layers=Draw::PulsePanel;
            return;
        }
        // H_E_L_Ltx.cp_flameblend1: two panners share a fire bitmap.
        // Its independent opacity ramp belongs to the sky ring's fixed
        // mesh UVs. Moving it with diffuse exposes the ring's endpoints.
        if(r->op==CombineOp::AlphaBlendWithMask&&r->mask<0&&left==base&&right&&
           right->texCacheId==d.texture&&d.layers==Draw::TextureAlpha&&stage(1)&&
           stage(1)->texCacheId==d.opacity&&d.opacity!=d.texture&&
           d.blend==unsigned(BlendMode::AlphaBlend)&&!d.ui&&!d.target){
            a=right;b=base;opacity=stage(1);
            d.layers|=Draw::SharedMask;
            if(r->invertMask)d.layers|=Draw::InvertMask;
            return;
        }
        if(crt&&r->op==CombineOp::Multiply&&left&&!left->isCubemap&&left->texCacheId==base->texCacheId&&
           right&&!right->isCubemap&&stage(3)&&!stage(3)->isCubemap&&right->texCacheId==stage(3)->texCacheId&&
           right->texCacheId!=base->texCacheId&&(m.legacySlotMask&12)==12&&stage(2)&&stage(2)->isCubemap&&
           m.specMaskExpr<0&&!d.layers&&!d.opacity&&!d.blend&&!d.ui&&!d.target){
            // Dom-goose.Anim.screenAB1. AddExprStage can allocate another
            // slot for the same bitmap when the UV descriptors differ.
            // Keep stage 0's panner and stage 3's fixed MonitorFade UVs.
            a=b=stage(3);
            env=stage(2);
            d.opacity=a->texCacheId;
            d.specular=env->texCacheId;
            d.environment=true;
            d.layers|=Draw::Crt;
        }else if(r->op==CombineOp::Add&&left==base&&right&&!right->isCubemap&&
           (m.legacySlotMask&12)==12&&stage(2)&&stage(2)->isCubemap&&stage(3)&&
           !stage(3)->isCubemap&&m.specMaskExpr<0&&!d.opacity&&!d.lightmap){
            // CTF cloth. The colour overlay and the gloss map have their
            // own UVs. The diffuse alpha cuts holes in the fabric.
            a=right;b=stage(3);env=stage(2);
            d.opacity=a->texCacheId;d.lightmap=b->texCacheId;d.specular=env->texCacheId;
            d.layers|=Draw::AddSpecMask;
            // UnrealGame.CTFFlag is unlit. Its FinalBlend specifies
            // alpha test 83 on the same bitmap that colours the cloth.
            if(m.twoSided&&m.alphaTest&&m.alphaRef==83&&d.blend==unsigned(BlendMode::AlphaBlend)&&
               stage(1)&&stage(1)->texCacheId==base->texCacheId)
                emissive=true;
        }else if(r->op==CombineOp::AlphaBlendWithMask&&left==base&&mask&&!mask->isCubemap) {
            if(right==mask&&right!=base&&m.selfIllumExprRef==m.diffuseExprRef&&
               d.blend==unsigned(BlendMode::Additive)&&(m.legacySlotMask&12)==12&&
               stage(2)&&stage(2)->isCubemap&&stage(3)&&!stage(3)->isCubemap&&
               m.specMaskExpr<0&&!d.opacity&&!d.lightmap){
                // XGameTextures.SuperPickups.MHInnerS. The bubbles and
                // blue liquid pan independently under a fixed gloss mask.
                a=right;b=stage(3);env=stage(2);
                d.opacity=a->texCacheId;d.lightmap=b->texCacheId;d.specular=env->texCacheId;
                d.layers|=Draw::Vial;
                emissive=true;
            }else if(right&&right->texCacheId==base->texCacheId&&mask->texCacheId==base->texCacheId) {
                // Same bitmap sampled with three independent UV transforms.
                const auto* spec=stage(2);
                if((m.legacySlotMask&4)&&spec&&spec->isCubemap&&!(m.legacySlotMask&8)&&
                   m.specMaskExpr<0&&!m.performLightingOnSpecular&&!m.modulateSpecular2X) {
                    // This term is independent of the baked diffuse lightmap.
                    // Missing it turns unlit areas of the pool black.
                    env=spec;
                    d.specular=spec->texCacheId;
                    if(d.blend==unsigned(BlendMode::AlphaBlend)){
                        // Opacity attenuates the diffuse layer. The separately
                        // authored specular pass remains additive even on
                        // clear texels, matching the fixed-function passes.
                        d.blend=unsigned(BlendMode::Premultiplied);
                        d.layers|=Draw::SharedMaskSpecAlpha;
                    }else d.layers|=Draw::SharedMaskSpec;
                }else d.layers|=Draw::SharedMask;
                a=right;b=mask;
                if(d.layers&Draw::TextureAlpha)opacity=stage(1);
            } else if(const auto* product=node(r->arg2);product&&product->op==CombineOp::Multiply&&
                      product->arg1==r->mask&&!product->modulate2X&&!product->modulate4X&&
                      m.selfIllumExprRef==m.diffuseExprRef&&!(d.layers&Draw::TextureAlpha)) {
                const auto* other=stage(product->arg2);
                if(!other||other->isCubemap)return;
                // A * (1-B.a) + (B*C) * B.a. The result is also the
                // self-illumination, so neither slot is needed for lighting.
                a=mask;b=other;
                d.layers|=Draw::MaskedProduct;
                d.lightmap=a->texCacheId;
                d.opacity=b->texCacheId;
                emissive=true;
            } else return;
            if(r->invertMask)d.layers|=Draw::InvertMask;
        } else if(r->op==CombineOp::AddWithMaskMod&&left&&left->isCubemap&&
                  right==base&&mask==base&&!d.opacity) {
            env=left;
            d.layers|=Draw::EnvMask;
            d.opacity=env->texCacheId;
            if(r->invertMask)d.layers|=Draw::InvertMask;
        } else if(r->op==CombineOp::Add&&right==base&&m.selfIllumExprRef==m.diffuseExprRef) {
            // Emissive core: constant + rotating reflection + scrolling bitmap.
            const auto* sum=node(r->arg1);
            if(!sum||sum->op!=CombineOp::Add||sum->arg1<kExprConstBase||
               sum->arg1>=kExprConstBase+int(kMaxExtraConstColors))return;
            const auto* texture=stage(sum->arg2);
            if(!texture||!texture->isCubemap)return;
            env=texture;
            add=m.extraConstColors[sum->arg1-kExprConstBase];
            d.lightmap=env->texCacheId;
            const auto* spec=stage(2);
            const auto* specMask=stage(3);
            // Some translucent emitters reuse the panner as their
            // specularity mask. Keep the camera-space highlight separate
            // from the rotating world-space environment.
            if((m.legacySlotMask&12)==12&&spec&&!spec->isCubemap&&spec->coordSource==11&&
               specMask&&specMask->texCacheId==base->texCacheId&&mask==base) {
                highlight=spec;
                d.specular=spec->texCacheId;
                d.layers|=Draw::EnvAddSpec;
            }else d.layers|=Draw::EnvAdd;
            emissive=true;
        }
    }

    static void mapUV(const TexStageDesc& stage,const GeoVertex& g,float* dst) {
        const auto& t=stage.texMatrix.m;
        const auto& uv=g.uv[stage.coordSource>=0&&stage.coordSource<8?stage.coordSource:0];
        const int bias=stage.texCoordCount==2?8:12;
        dst[0]=uv[0]*t[0]+uv[1]*t[4]+t[bias];
        dst[1]=uv[0]*t[1]+uv[1]*t[5]+t[bias+1];
    }

    utvk::LayerVertex map(const RenderState& s,const GeoVertex& g)const {
        utvk::LayerVertex out{};
        if(a){
            mapUV(*a,g,out.a);
            mapUV(*b,g,out.a+2);
            if(opacity)mapUV(*opacity,g,out.b);
        }
        if(pulse){
            // No environment map on these combiners. Carry the evaluated
            // UE2 FadeColor in the otherwise unused three-component slot.
            out.reflection[0]=pulse->r;out.reflection[1]=pulse->g;out.reflection[2]=pulse->b;
        }
        if(!env)return out;
        const auto transform=[](const Mat4& mat,Vec3 v,float w){
            const auto& t=mat.m;
            return Vec3{v.x*t[0]+v.y*t[4]+v.z*t[8]+w*t[12],
                        v.x*t[1]+v.y*t[5]+v.z*t[9]+w*t[13],
                        v.x*t[2]+v.y*t[6]+v.z*t[10]+w*t[14]};
        };
        auto p=transform(s.view,transform(s.model,{g.x,g.y,g.z},1),1);
        auto n=transform(s.view,transform(s.model,{g.normal[0],g.normal[1],g.normal[2]},0),0);
        float factor=2*(p.x*n.x+p.y*n.y+p.z*n.z)/std::max(n.x*n.x+n.y*n.y+n.z*n.z,1.e-12f);
        Vec3 ray{p.x-factor*n.x,p.y-factor*n.y,p.z-factor*n.z};
        if(highlight||!env->isCubemap){
            float scale=.5f/sqrtf(std::max(ray.x*ray.x+ray.y*ray.y+ray.z*ray.z,1.e-12f));
            Vec3 uv{.5f+ray.x*scale,.5f+ray.y*scale,1};
            const auto& matrix=(highlight?highlight:env)->texMatrix;
            auto xy=transform(matrix,uv,0);
            if(!env->isCubemap){
                // Apply the TexRotator before the projective divide. UE2
                // stores Q in column 2, except on explicit 4D coordinates.
                const auto& t=matrix.m;
                out.reflection[0]=xy.x;
                out.reflection[1]=xy.y;
                out.reflection[2]=!env->projected?1.f:env->texCoordCount==4?
                    uv.x*t[3]+uv.y*t[7]+t[11]:xy.z;
                return out;
            }
            out.a[0]=xy.x;out.a[1]=xy.y;
        }
        if(env->coordSource!=11) {
            // The orthogonal camera basis takes view directions back to world space.
            const auto& t=s.view.m;
            ray={ray.x*t[0]+ray.y*t[1]+ray.z*t[2],
                 ray.x*t[4]+ray.y*t[5]+ray.z*t[6],
                 ray.x*t[8]+ray.y*t[9]+ray.z*t[10]};
        }
        auto r=transform(env->texMatrix,ray,0);
        out.reflection[0]=r.x;out.reflection[1]=r.y;out.reflection[2]=r.z;
        if(!a){out.b[0]=add.r;out.b[1]=add.g;out.b[2]=add.b;}
        return out;
    }
};
