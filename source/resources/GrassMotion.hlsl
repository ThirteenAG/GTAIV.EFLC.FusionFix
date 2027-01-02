// G-buffer outputs of gta_defaultVS4/5, including the previous unjittered clip position.
row_major float4x4 World : register(c0);
row_major float4x4 Clip : register(c8);
float4 GlobalScalars : register(c39);
float4 GlobalScalars2 : register(c40);
float4 DayNight : register(c45);
float3 AnimU : register(c208);
float3 AnimV : register(c209);
float4 TreeWind : register(c233);
row_major float4x4 PreviousClip : register(c240);
float4 PreviousTreeWind : register(c246);

float4 Player : register(c180);
float4 Wind : register(c181);
float4 Vehicles[8] : register(c182);
float4 PreviousPlayer : register(c190);
float4 PreviousWind : register(c191);
float4 PreviousVehicles[8] : register(c192);
float4 Flutter : register(c200);
float4 Shape : register(c201);
float4 NormalTarget : register(c202);

struct Vertex
{
    float3 position : POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
    float3 normal : NORMAL;
};

struct Instance
{
    row_major float4x4 world : TEXCOORD1;
    row_major float4x4 clip : TEXCOORD5;
    row_major float4x4 previous : TEXCOORD9;
};

struct Output
{
    float4 position : POSITION;
    float2 uv : TEXCOORD0;
    float4 normal : TEXCOORD1;
    float4 color : COLOR;
    float4 world : TEXCOORD6;
    float fade : TEXCOORD7;
    float4 previous : TEXCOORD8;
    float4 depth : TEXCOORD9;
};

float3 Contact(float3 position, float height, float4 player, float4 vehicles[8], float rangeSq)
{
    float3 delta = position - player.xyz;
    [branch] if (dot(delta.xy, delta.xy) > rangeSq || Shape.w == 0)
        return 0;
    float d2 = dot(delta, delta);
    float falloff = saturate(1 - d2 / (0.75 * 0.75));
    float3 push = float3(delta.xy * (player.w * falloff), 0);

    // Each pair holds the rear cap and the axis to the front cap.
    [unroll] for (int i = 0; i < 8; i += 2)
    {
        float4 cap = vehicles[i];
        float4 axis = vehicles[i + 1];
        [branch] if (cap.w > 0)
        {
            float2 fromRear = position.xy - cap.xy;
            float t = saturate(dot(fromRear, axis.xy) * axis.w);
            float2 separation = fromRear - axis.xy * t;
            float ground = cap.z + axis.z * t;
            float distSq = dot(separation, separation);
            float fraction = distSq / (cap.w * cap.w);
            float bend = abs(position.z - ground) <= 2 ? saturate(1 - fraction) : 0;
            push.xy += separation * rsqrt(max(distSq, 1e-6)) * (cap.w * bend);
            float down = fraction < 0.25 && bend > 0 ? ground - 0.25 - position.z : (ground - position.z) * bend;
            push.z = min(push.z, down);
        }
    }
    return push * (Shape.w * saturate(height * 3));
}

float3 Bend(float3 position, float height, float phase, float weight, float4 wind, float4 player, float4 vehicles[8],
            float3 right, float3 forward, float3 up, float3 inverseScale)
{
    // One horizontal sine along the clump's local diagonal, plus vertical flutter.
    float2 wave = sin((frac(phase + wind.z * Flutter.zw) - 0.5) * 6.2831853);
    float2 displacement = wave * Flutter.xy * weight;
    float3 local = displacement.xxy * inverseScale;

    // Wind and player contact act in world space. The woody base gets neither.
    float2 offset = wind.xy * min(height, 1.5) * weight * lerp(0.25, 1, Shape.w);
    float3 world = position + right * local.x + forward * local.y + up * local.z + float3(offset, 0);
    float3 push = Contact(world, height, player, vehicles, wind.w) + float3(offset, 0);
    local += float3(dot(push, right), dot(push, forward), push.z * up.z) * inverseScale * inverseScale;
    return local;
}

Output Transform(Vertex v, float4x4 world, float4x4 clip, float4x4 previous, float2 lighting, float fade,
                 float3 offset, float3 last)
{
    float3 local = v.position + offset;

    Output o;
    o.position = mul(float4(local, 1), clip);
    o.previous = mul(float4(v.position + last, 1), previous);
    o.world = float4(mul(float4(local, 1), world).xyz, 1);
    o.depth = float4(dot(clip[2].xyw, clip[2].xyw).xx, o.position.zw);
    o.normal = float4(normalize(mul(v.normal, (float3x3)world) + 1e-5), o.position.w);
    o.uv = float2(dot(AnimU, float3(v.uv, 1)), dot(AnimV, float3(v.uv, 1)));
    float baked = (dot(DayNight.xy, v.color.xy) * lighting.x - 1) * lighting.y + 1;
    o.color = float4(baked.xx, v.color.zw);
    o.fade = fade;
    return o;
}

Output Animate(Vertex v, float4x4 world, float4x4 clip, float4x4 previous, float2 lighting, float fade)
{
    float3 position = mul(float4(v.position, 1), world).xyz;
    float3 right = world[0].xyz;
    float3 forward = world[1].xyz;
    float3 up = world[2].xyz;
    float3 inverseScale = rsqrt(max(float3(dot(right, right), dot(forward, forward), dot(up, up)), 1e-6));
    float height = max(0, v.position.z / inverseScale.z);
    // IV uses vertex colours for lighting. Infer flexibility from local height.
    float layer = saturate((v.position.z * Shape.x - Shape.y) / (1 - Shape.y));
    float weight = lerp(layer, layer * layer, Shape.z);
    float phase = frac(dot(world[3].xy, float2(0.75488, 0.56984))) + dot(v.position.xy, float2(0.18, 0.12));
    float3 offset = Bend(position, height, phase, weight, Wind, Player, Vehicles, right, forward, up, inverseScale);
    float3 last = Bend(position, height, phase, weight, PreviousWind, PreviousPlayer, PreviousVehicles, right, forward, up, inverseScale);
    return Transform(v, world, clip, previous, lighting, fade, offset, last);
}

// IV's gta_trees sway runs in model space before placement scaling.
float3 TreeOffset(float3 p, float angle, float4 player, float4 vehicles[8], float rangeSq)
{
    float radius = length(p);
    float amplitude = 0.01 + 0.005 * radius;
    float3 tangent = normalize(float3(p.y, -p.x, 0) + 1e-5) * amplitude;
    float3 binormal = normalize(cross(tangent, p) + 1e-5) * (0.5 * amplitude);
    float phase = frac(radius * angle * 0.0318309888 + 0.5) * 6.28318548 - 3.14159274;
    float3 offset = tangent * sin(phase) + binormal * cos(phase);

    // With Grass Motion enabled, anchor woody stems and allow contact on weeds.
    float tip = saturate((p.z * Shape.x - Shape.y) / (1 - Shape.y));
    offset *= lerp(1, 0.65 * tip, saturate(rangeSq) * (1 - Shape.w));
    float3 push = Contact(mul(float4(p + offset, 1), World).xyz, p.z, player, vehicles, rangeSq);
    float3 right = World[0].xyz, forward = World[1].xyz, up = World[2].xyz;
    offset += float3(dot(push, right), dot(push, forward), push.z * up.z) /
              max(float3(dot(right, right), dot(forward, forward), dot(up, up)), 1e-6);
    return offset;
}

Output TreeMotion(Vertex v)
{
    float3 offset = TreeOffset(v.position, TreeWind.x, Player, Vehicles, Wind.w);
    float3 last = TreeOffset(v.position, PreviousTreeWind.x, PreviousPlayer, PreviousVehicles, PreviousWind.w);
    return Transform(v, World, Clip, PreviousClip, float2(GlobalScalars.z, GlobalScalars2.z), 1, offset, last);
}

Output Grass(Vertex v)
{
    return Animate(v, World, Clip, PreviousClip, float2(GlobalScalars.z, GlobalScalars2.z), 1);
}

Output MixedGrass(Vertex v)
{
    v.normal = normalize(NormalTarget.xyz - v.position);
    return Grass(v);
}

Output GrassInstanced(Vertex v, Instance i)
{
    return Animate(v, i.world, i.clip, i.previous, float2(i.world[1].w, i.world[2].w), i.world[0].w);
}
