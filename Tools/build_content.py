"""Generates every asset the game needs. Run through Tools/build_content.sh after editing."""
import unreal

MEL = unreal.MaterialEditingLibrary
P = unreal.MaterialProperty
T = unreal.CustomMaterialOutputType
AT = unreal.AssetToolsHelpers.get_asset_tools()
DIR = "/Game/Materials"


def material(name, **props):
    path = f"{DIR}/{name}"
    if unreal.EditorAssetLibrary.does_asset_exist(path):
        m = unreal.EditorAssetLibrary.load_asset(path)
        MEL.delete_all_material_expressions(m)
    else:
        m = AT.create_asset(name, DIR, unreal.Material, unreal.MaterialFactoryNew())
    for k, v in props.items():
        m.set_editor_property(k, v)
    return m


def node(m, cls, x=-600, y=0, **props):
    e = MEL.create_material_expression(m, getattr(unreal, "MaterialExpression" + cls), x, y)
    for k, v in props.items():
        e.set_editor_property(k, v)
    return e


def custom(m, code, out, inputs, y=0):
    """inputs: {name: (expression, output_name)}"""
    pins = []
    for n in inputs:
        i = unreal.CustomInput()
        i.set_editor_property("input_name", n)
        pins.append(i)
    e = node(m, "Custom", -200, y, code=code, output_type=out, inputs=pins)
    for n, (src, pin) in inputs.items():
        if not MEL.connect_material_expressions(src, pin, e, n):
            raise RuntimeError(f"{m.get_name()}: could not connect {n}")
    return e


def out(e, prop, pin=""):
    if not MEL.connect_material_property(e, pin, prop):
        raise RuntimeError(f"could not connect {prop}")


def const(m, v, prop):
    out(node(m, "Constant", r=v), prop)


def finish(m, *usages):
    for u in usages:
        MEL.set_base_material_usage(m, u)
    errors = MEL.recompile_material(m)
    if errors:
        raise RuntimeError(f"{m.get_name()}: {list(errors)}")
    unreal.EditorAssetLibrary.save_loaded_asset(m)
    unreal.log(f"built {m.get_name()}")


ISM = unreal.MaterialUsage.MATUSAGE_INSTANCED_STATIC_MESHES

# Roughness doubles as a code for the outline pass: 1.0 = snow (silhouettes only), 0.5 or below 0.3 (ice) = never outlined, else full ink.

# --- M_Toon: vertex colour, alpha < 1 glows -----------------------------------------------------
m = material("M_Toon")
vc = node(m, "VertexColor")
rnd = node(m, "PerInstanceRandom")
out(custom(m, "return pow(C, 2.2) * lerp(0.82, 1.12, R);", T.CMOT_FLOAT3, {"C": (vc, ""), "R": (rnd, "")}), P.MP_BASE_COLOR)
out(custom(m, "return pow(C, 2.2) * (1 - A) * 4.0;", T.CMOT_FLOAT3, {"C": (vc, ""), "A": (vc, "A")}, 200), P.MP_EMISSIVE_COLOR)
const(m, 0.8, P.MP_ROUGHNESS)
const(m, 0.0, P.MP_SPECULAR)
finish(m, ISM)

# --- M_Tree: as M_Toon, but dissolves where it would hide the cat ----------------------------------
mpc_path = f"{DIR}/MPC_View"
if not unreal.EditorAssetLibrary.does_asset_exist(mpc_path):
    mpc = AT.create_asset("MPC_View", DIR, unreal.MaterialParameterCollection, unreal.MaterialParameterCollectionFactoryNew())
    p = unreal.CollectionVectorParameter()
    p.set_editor_property("parameter_name", "Cat")
    mpc.set_editor_property("vector_parameters", [p])
    unreal.EditorAssetLibrary.save_loaded_asset(mpc)
mpc = unreal.EditorAssetLibrary.load_asset(mpc_path)

m = material("M_Tree", blend_mode=unreal.BlendMode.BLEND_MASKED)
vc = node(m, "VertexColor")
rnd = node(m, "PerInstanceRandom")
wp = node(m, "WorldPosition")
cam = node(m, "CameraPositionWS")
cat = node(m, "CollectionParameter", collection=mpc, parameter_name="Cat")
out(custom(m, "return pow(C, 2.2) * lerp(0.82, 1.12, R);", T.CMOT_FLOAT3, {"C": (vc, ""), "R": (rnd, "")}), P.MP_BASE_COLOR)
mask = custom(m, """
float3 a = Cat.xyz - Cam, p = WP - Cam;
float len = length(a);
float s = dot(p, a) / max(len, 1);
// Distance from the sight line, for anything in front of the cat; also clears foliage the camera is inside.
float d = length(p - a * (s / max(len, 1)));
float keep = s > len - 250 || s < 0 ? 1 : smoothstep(270, 310, d);
keep = min(keep, smoothstep(280, 340, length(p)));
float2 q = floor(Parameters.SvPosition.xy);
float dither = frac(52.9829189 * frac(dot(q, float2(0.06711056, 0.00583715))));
return keep > dither + 0.001 ? 1 : 0;
""", T.CMOT_FLOAT1, {"Cat": (cat, ""), "Cam": (cam, ""), "WP": (wp, "")}, 300)
solid = node(m, "Constant", r=1.0)
sw = node(m, "ShadowReplace")
if not (MEL.connect_material_expressions(mask, "", sw, "Default") and MEL.connect_material_expressions(solid, "", sw, "Shadow")):
    raise RuntimeError("M_Tree: shadow switch")
out(sw, P.MP_OPACITY_MASK)
const(m, 0.8, P.MP_ROUGHNESS)
const(m, 0.0, P.MP_SPECULAR)
finish(m, ISM)

# --- M_Puff: snow dust and flakes ---------------------------------------------------------------
m = material("M_Puff")
out(node(m, "Constant3Vector", constant=unreal.LinearColor(0.86, 0.92, 1.0, 1)), P.MP_BASE_COLOR)
out(node(m, "Constant3Vector", constant=unreal.LinearColor(0.05, 0.06, 0.08, 1)), P.MP_EMISSIVE_COLOR)
const(m, 0.5, P.MP_ROUGHNESS)
const(m, 0.0, P.MP_SPECULAR)
finish(m, ISM)

# --- M_Grain: loose snow; roughness 1 keeps ink off individual grains ------------------------------
m = material("M_Grain")
rnd = node(m, "PerInstanceRandom")
out(custom(m, "return lerp(float3(0.80, 0.88, 0.97), float3(0.91, 0.95, 0.99), R);", T.CMOT_FLOAT3, {"R": (rnd, "")}), P.MP_BASE_COLOR)
const(m, 1.0, P.MP_ROUGHNESS)
const(m, 0.0, P.MP_SPECULAR)
finish(m, ISM)

# --- M_Snow -------------------------------------------------------------------------------------
# Vertex colour: R groomed, G track imprint, B bare rock, A all but ice. UV0: metres across the tiller, metres along the track.
RIDGES = """
float g = smoothstep(0.42, 0.58, C.r);
float t = smoothstep(0.6, 0.95, C.g) * (1 - g);
float u = UV.x / 0.17, v = UV.y / 0.34;
// Fade each pattern out before it can alias.
float fu = g * saturate(1.3 - 2.2 * fwidth(u));
float fv = t * saturate(1.3 - 2.2 * fwidth(v));
float ridge = 0.5 + 0.5 * cos(6.28318 * u);
float cleat = smoothstep(0.25, 0.6, 0.5 + 0.5 * cos(6.28318 * v));
"""
m = material("M_Snow", tangent_space_normal=False)
vc = node(m, "VertexColor")
uv = node(m, "TextureCoordinate")
wp = node(m, "WorldPosition")
vn = node(m, "VertexNormalWS")
src = {"C": (vc, ""), "UV": (uv, ""), "WP": (wp, ""), "N": (vn, "")}
look = {"C": (vc, ""), "UV": (uv, ""), "WP": (wp, ""), "A": (vc, "A"), "Cam": (node(m, "CameraPositionWS"), "")}
ICE = "float ice = smoothstep(0.4, 0.6, 1 - A);\n"
out(custom(m, RIDGES + ICE + """
float3 powder = float3(0.86, 0.91, 0.97);
// Soft painterly wind-drift bands in the untouched snow.
float2 w = WP.xy / 100;
float drift = sin(w.x * 0.21 + 2.1 * sin(w.y * 0.063)) * sin(w.y * 0.17 + 1.7 * sin(w.x * 0.071));
powder = lerp(powder, float3(0.74, 0.84, 0.96), smoothstep(0.25, 0.32, drift) * 0.45);
float3 cord = lerp(float3(0.52, 0.72, 0.93), float3(0.24, 0.46, 0.78), (1 - ridge) * fu);
float3 track = lerp(float3(0.66, 0.76, 0.89), float3(0.42, 0.55, 0.75), (1 - cleat) * fv);
float3 c = lerp(powder, track, t);
c = lerp(c, cord, g);
float strata = sin(WP.z / 100 * 1.6 + 1.4 * sin(w.x * 0.11) + 1.4 * sin(w.y * 0.13));
float3 rock = lerp(float3(0.16, 0.17, 0.22), float3(0.24, 0.25, 0.31), smoothstep(-0.1, 0.1, strata));
c = lerp(c, rock, smoothstep(0.35, 0.6, C.b));
if (ice <= 0) return c;
// Natural ice: deep and blue where you look down into it, taking the colour of the sky further off. Clouded in patches.
float3 eye = Cam - WP;
float graze = pow(1 - saturate(eye.z / max(1, length(eye))), 3);
float cloud = sin(w.x * 0.55 + 1.9 * sin(w.y * 0.41)) * sin(w.y * 0.47 + 1.6 * sin(w.x * 0.37));
float3 deep = lerp(float3(0.16, 0.40, 0.58), float3(0.27, 0.53, 0.69), smoothstep(-0.05, 0.05, cloud));
// Streaks of light lying across it, as a painter would show a shine. They follow the viewer.
float2 away = normalize(eye.xy + 0.001);
float s = dot(w - Cam.xy / 100, away) * 0.9 + 0.12 * dot(w - Cam.xy / 100, float2(-away.y, away.x));
float shine = smoothstep(0.86, 0.90, sin(s + 1.3 * sin(s * 0.37))) * (0.25 + 0.5 * graze);
float3 sheet = lerp(lerp(deep, float3(0.55, 0.76, 0.90), graze * 0.8), float3(0.88, 0.96, 1.0), shine);
return lerp(c, sheet, ice);
""", T.CMOT_FLOAT3, look), P.MP_BASE_COLOR)
out(custom(m, RIDGES + """
// Bump from the ridge height field, so ridges follow the curve the cat actually drove.
float h = ridge * fu * 4.0 + cleat * fv * 5.0;
float3 px = ddx(WP), py = ddy(WP);
float3 r1 = cross(py, N), r2 = cross(N, px);
float det = dot(px, r1);
float3 grad = sign(det) * (ddx(h) * r1 + ddy(h) * r2);
return normalize(abs(det) * N - grad + N * 1e-5);
""", T.CMOT_FLOAT3, src, 300), P.MP_NORMAL)
out(custom(m, ICE + "return lerp(1.0, 0.2, ice);", T.CMOT_FLOAT1, {"A": (vc, "A")}, 500), P.MP_ROUGHNESS)
out(custom(m, ICE + "return 0.45 * ice;", T.CMOT_FLOAT1, {"A": (vc, "A")}, 600), P.MP_SPECULAR)   # lamps and a low sun glitter in it
finish(m)

# --- M_Grade, M_GradeLine: how far the snow is from the staked grade ------------------------------
# UV0.x: metres above (+) or below (-) the grade. UV0.y: 0 on the centre line, 1 at the edge of the lane.
GRADE = """
float e = UV.x, a = abs(e);
// Flat steps, like a printed map: 8, 20, 40, 70 cm.
float s = a < 0.08 ? 0 : a < 0.20 ? 1 : a < 0.40 ? 2 : a < 0.70 ? 3 : 4;
float3 hi = s < 2 ? float3(1.0, 0.42, 0.25) : s < 3 ? float3(0.95, 0.16, 0.08) : s < 4 ? float3(0.70, 0.03, 0.03) : float3(0.38, 0.0, 0.02);
float3 lo = s < 2 ? float3(0.25, 0.62, 1.0) : s < 3 ? float3(0.06, 0.30, 0.95) : s < 4 ? float3(0.02, 0.12, 0.65) : float3(0.01, 0.04, 0.34);
float3 c = s < 1 ? float3(0.10, 0.75, 0.20) : e > 0 ? hi : lo;
"""
for name, line in (("M_Grade", False), ("M_GradeLine", True)):
    m = material(name, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, blend_mode=unreal.BlendMode.BLEND_TRANSLUCENT, two_sided=True, disable_depth_test=line)
    src = {"UV": (node(m, "TextureCoordinate"), "")}
    if line:
        out(custom(m, GRADE + "return c * 0.8;", T.CMOT_FLOAT3, src), P.MP_EMISSIVE_COLOR)
        src["Scene"] = (node(m, "SceneDepth"), "")
        src["Mine"] = (node(m, "PixelDepth"), "")
        src["Rough"] = (node(m, "SceneTexture", scene_texture_id=unreal.SceneTextureId.PPI_ROUGHNESS), "Color")
        # Under the snow (roughness 1) the line still shows, fainter; behind a machine, a tree or a hill it does not.
        out(custom(m, "float d = Mine - Scene; return d < 6 ? 0.95 : Rough.r > 0.93 ? 0.55 * (1 - smoothstep(250, 450, d)) : 0;", T.CMOT_FLOAT1, src, 300), P.MP_OPACITY)
    else:
        out(custom(m, GRADE + """
// Height curves every 10 cm.
float k = e / 0.10, w = fwidth(k);
float curve = (1 - smoothstep(0.6 * w, 1.6 * w, abs(frac(k - 0.5) - 0.5))) * saturate(1.4 - 2.5 * w);
return c * lerp(1, 0.3, curve) * 0.62;
""", T.CMOT_FLOAT3, src), P.MP_EMISSIVE_COLOR)
        out(custom(m, "return UV.y > 1 ? 0 : 0.84;", T.CMOT_FLOAT1, src, 300), P.MP_OPACITY)
    finish(m)

# --- M_Sky --------------------------------------------------------------------------------------
m = material("M_Sky", shading_model=unreal.MaterialShadingModel.MSM_UNLIT, two_sided=True)
wp = node(m, "WorldPosition")
cam = node(m, "CameraPositionWS")
V = lambda n: (node(m, "VectorParameter", parameter_name=n, default_value=unreal.LinearColor(0.3, 0.5, 0.8, 1)), "")
stars = node(m, "ScalarParameter", parameter_name="Stars", default_value=0.0)
time = node(m, "Time")
out(custom(m, """
float3 d = normalize(WP - Cam);
float up = saturate(d.z);
float3 c = lerp(Horizon, Zenith, pow(smoothstep(0.0, 0.75, up), 0.6));
float s = dot(d, normalize(SunDir));
c += SunCol * (0.10 * pow(saturate(s), 24) + 1.6 * smoothstep(0.9993, 0.9996, s));
// Long brush-stroke clouds: hard-edged streaks on a flat layer.
if (d.z > 0.03)
{
    float2 p = d.xy / (d.z + 0.12) * 2.2 + Time * 0.004;
    float a = sin(p.y * 5.2 + 1.3 * sin(p.x * 0.9)) + 0.6 * sin(p.y * 11.7 + 2.0 * sin(p.x * 1.7 + 2.0));
    float b = sin(p.x * 1.3 + 2.2 * sin(p.y * 1.1)) + 0.5 * sin(p.x * 3.7 + p.y * 2.0);
    float k = smoothstep(1.55, 1.75, a + b) * smoothstep(0.03, 0.14, d.z);
    c = lerp(c, lerp(Horizon * 1.15, SunCol * 0.32, 0.45) + 0.02, k * 0.85);
}
float3 q = floor(d * 260);
float r = frac(sin(dot(q, float3(12.9898, 78.233, 37.719))) * 43758.5453);
c += Stars * step(0.9988, r) * up * 0.9;
return c;
""", T.CMOT_FLOAT3, {"WP": (wp, ""), "Cam": (cam, ""), "Zenith": V("Zenith"), "Horizon": V("Horizon"), "SunDir": V("SunDir"), "SunCol": V("SunCol"),
    "Stars": (stars, ""), "Time": (time, "")}), P.MP_EMISSIVE_COLOR)
finish(m)

# --- PP_Toon: ink outlines ----------------------------------------------------------------------
m = material("PP_Toon", material_domain=unreal.MaterialDomain.MD_POST_PROCESS, blendable_location=unreal.BlendableLocation.BL_SCENE_COLOR_AFTER_DOF)
S = unreal.SceneTextureId
tex = {n: (node(m, "SceneTexture", scene_texture_id=i), "Color") for n, i in
       {"Col": S.PPI_POST_PROCESS_INPUT0, "Dep": S.PPI_SCENE_DEPTH, "Nrm": S.PPI_WORLD_NORMAL, "Rgh": S.PPI_ROUGHNESS}.items()}
out(custom(m, """
float2 uv = GetDefaultSceneTextureUV(Parameters, 14);
float2 px = GetSceneTextureViewSize(14).zw;
float d0 = Dep.r, r0 = Rgh.r;
float3 n0 = Nrm.xyz;
if (d0 > 1500000 || abs(r0 - 0.5) < 0.06 || r0 < 0.3) return Col.rgb;
float w = max(1.0, GetSceneTextureViewSize(14).y / 1080.0) * lerp(1.35, 0.8, saturate(d0 / 12000));
float2 o[4] = { float2(1, 0), float2(0, 1), float2(0.7, 0.7), float2(0.7, -0.7) };
float sil = 0, crease = 0;
for (int i = 0; i < 4; i++)
{
    float2 a = uv + o[i] * px * w, b = uv - o[i] * px * w;
    float da = SceneTextureLookup(a, 1, false).r, db = SceneTextureLookup(b, 1, false).r;
    // The second difference ignores surfaces that are merely seen edge-on. Positive only: ink stays on the nearer object.
    sil = max(sil, (da + db - 2 * d0) / d0);
    float3 na = SceneTextureLookup(a, 8, false).xyz, nb = SceneTextureLookup(b, 8, false).xyz;
    crease = max(crease, 1 - min(dot(n0, na), dot(n0, nb)));
}
bool snow = r0 > 0.93;
float e = snow ? smoothstep(0.05, 0.12, sil) * 0.65 : max(smoothstep(0.012, 0.03, sil), smoothstep(0.35, 0.6, crease) * (1 - saturate((d0 - 3000) / 5000)));
e *= 1 - 0.85 * smoothstep(5000, 60000, d0);
return lerp(Col.rgb, Col.rgb * 0.06 + float3(0.002, 0.003, 0.008), saturate(e));
""", T.CMOT_FLOAT3, tex), P.MP_EMISSIVE_COLOR)
finish(m)

# --- Empty level: the game mode builds the world ------------------------------------------------
if not unreal.EditorAssetLibrary.does_asset_exist("/Game/Maps/Mountain"):
    world = unreal.EditorLoadingAndSavingUtils.new_blank_map(False)
    if not unreal.EditorLoadingAndSavingUtils.save_map(world, "/Game/Maps/Mountain"):
        raise RuntimeError("could not save map")
unreal.log("CONTENT OK")
