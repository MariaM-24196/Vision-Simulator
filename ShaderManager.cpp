// ShaderManager.cpp
#include "ShaderManager.h"
#include <iostream>
#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <string>

ShaderManager::ShaderManager() : currentProgram(0) {}

ShaderManager::~ShaderManager()
{
    // Unele efecte pot pointa la acelasi program
    // Se evita double-delete
    std::unordered_set<GLuint> deleted;
    for (auto& p : shaderPrograms)
        if (p.second != 0 && deleted.insert(p.second).second)
            glDeleteProgram(p.second);
}

const char* ShaderManager::commonVertexSource()
{
    return R"(
        #version 330 core
        layout (location = 0) in vec2 aPos;
        layout (location = 1) in vec2 aTexCoord;

        out vec2 TexCoord;

        void main() {
            gl_Position = vec4(aPos.xy, 0.0, 1.0);
            TexCoord = aTexCoord;
        }
    )";
}

bool ShaderManager::initialize()
{
    std::cout << "Initializare manager shadere..." << std::endl;

    // Se creeaza shaderele pentru toate efectele
    bool success = true;
    success = createPassthroughShader() && success;
    success = createMyopiaShader() && success;
    success = createHyperopiaShader() && success;
    success = createAstigmatismShader() && success;
    success = createPresbyopiaShader() && success;
    success = createRxCombinedShader() && success;
    success = createMacularAidShader() && success;
    success = createColorBlindShader() && success;
    success = createStrabismusPrismShader() && success;
    success = createCataractShader() && success;
    success = createGlaucomaShader() && success;

    // Daca vreun shader a esuat, nu are rost continuarea (mai ales ca PASSTHROUGH e necesar)
    if (!success)
    {
        std::cerr << "Eroare la initializarea shader-elor: cel putin un shader nu a fost compilat/nu a fost legat\n";
        return false;
    }

    // Verificare existenta shader de PASSTHROUGH (fallback)
    auto it = shaderPrograms.find(PASSTHROUGH);
    if (it == shaderPrograms.end())
    {
        std::cerr << "Eroare la initializare shader-elor: PASSTHROUGH lipseste\n";
        return false;
    }
    currentProgram = it->second;
    glUseProgram(currentProgram);

    // Fix: sampler-ul trebuie sa fie pe unit 0
    GLint loc = glGetUniformLocation(currentProgram, "screenTexture");
    if (loc != -1) glUniform1i(loc, 0);

    // Daca s-a ajuns aici, toate shaderele au fost create cu succes
    std::cout << "ShaderManager initializat cu succes!\n";
    return true;
}

void ShaderManager::useEffect(EffectType type)
{
    auto it = shaderPrograms.find(type);
    if (it == shaderPrograms.end()) it = shaderPrograms.find(PASSTHROUGH);
    if (it == shaderPrograms.end()) return;
    currentProgram = it->second;
    glUseProgram(currentProgram);

    // Fix: sampler-ul trebuie sa fie pe unit 0
    GLint loc = glGetUniformLocation(currentProgram, "screenTexture");
    if (loc != -1) glUniform1i(loc, 0);
}

bool ShaderManager::compileAndLinkShader(EffectType type, const char* vertexSource, const char* fragmentSource)
{
    GLuint vs = compileShader(GL_VERTEX_SHADER, vertexSource);
    if (!vs) return false;
    GLuint fs = compileShader(GL_FRAGMENT_SHADER, fragmentSource);
    if (!fs)
    {
        glDeleteShader(vs);
        return false;
    }

    // Linkare program
    GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);

    // Verificare linkare
    GLint ok = 0;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        char infoLog[1024];
        glGetProgramInfoLog(program, 1024, nullptr, infoLog);
        std::cerr << "Eroare link shader (" << static_cast<int>(type) << "): " << infoLog << std::endl;
        glDeleteShader(vs);
        glDeleteShader(fs);
        glDeleteProgram(program);
        return false;
    }

    // Shader-ele pot fi sterse dupa linkare, programul le retine intern
    glDeleteShader(vs);
    glDeleteShader(fs);
    shaderPrograms[type] = program;
    return true;
}

GLuint ShaderManager::compileShader(GLenum type, const char* source)
{
    GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    // Verificare compilare
    GLint ok = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        char infoLog[1024];
        glGetShaderInfoLog(shader, 1024, nullptr, infoLog);
        std::cerr << "Eroare compilare shader: " << infoLog << std::endl;
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

// ============================================================
// SHADERE
// ============================================================

bool ShaderManager::createPassthroughShader()
{
    // Passthrough simplu (fara efecte, pentru vedrea normala) - baza pentru toate celelalte shadere
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;

        void main() 
        {
            FragColor = texture(screenTexture, TexCoord);
        }
    )";
    return compileAndLinkShader(PASSTHROUGH, commonVertexSource(), fragmentSource);
}

bool ShaderManager::createMyopiaShader()
{
    // Asistiv: miopie => sharpen (unsharp) controlat de |SPH| cand SPH < 0
    // Nota: in practica, un simplu unsharp nu "corecteaza" optic miopia, dar creste lizibilitatea in imagine.
    const char* fs = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;
 
        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;
        uniform float dioptriiLeft;
        uniform float dioptriiRight;

        float amount01(float dAbs) { return clamp(dAbs / 6.0, 0.0, 1.0); }

        float radiusPx(float dAbs)
        {
            float a = amount01(dAbs);
            return mix(1.2, 4.2, a); // mai perceptibil
        }

        float gain(float dAbs)
        {
            float a = amount01(dAbs);
            return mix(0.45, 2.6, a);
        }

        vec3 gaussianBlur9(vec2 uv, vec2 dir, float radiusPx)
        {
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = dir * uTexelSize * r;

            float w0 = 0.227027;
            float w1 = 0.1945946;
            float w2 = 0.1216216;
            float w3 = 0.054054;
            float w4 = 0.016216;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv + stepUV * 4.0).rgb * w4;
            c += texture(screenTexture, uv - stepUV * 4.0).rgb * w4;
            return c;
        }

        vec3 blur2D(vec2 uv, float radiusPx)
        {
            vec3 bx = gaussianBlur9(uv, vec2(1.0, 0.0), radiusPx);
            vec3 by = gaussianBlur9(uv, vec2(0.0, 1.0), radiusPx);
            return mix(bx, by, 0.5);
        }

        vec3 unsharp(vec3 orig, vec3 blur, float gain)
        {
            vec3 detail = orig - blur;
            detail = clamp(detail, vec3(-0.30), vec3(0.30));
            return clamp(orig + detail * gain, 0.0, 1.0);
        }

        void main()
        {
            float dL = dioptriiLeft;
            float dR = dioptriiRight;
            float d = (TexCoord.x < 0.5) ? dL : dR;

            vec3 orig = texture(screenTexture, TexCoord).rgb;

            // Daca nu e miopie (SPH >= 0) sau este aproape 0, passthrough
            if (d >= -0.01)
            {
                FragColor = vec4(orig, 1.0);
                return;
            }

            float dAbs = abs(d);
            float a = amount01(dAbs);

            // Gradient centru -> margine: pentru miopie vrem mai mult ajutor in centru.
            vec2 center = vec2(0.5, 0.5);
            float dist = length(TexCoord - center);
            float centerW = 1.0 - smoothstep(0.0, 0.7, dist); // 1 in centru, 0 spre margine

            float adaptiveRadius = mix(radiusPx(dAbs), 0.6, centerW);
            float adaptiveGain = mix(gain(dAbs) * 0.8, gain(dAbs) * 1.15, centerW);

            vec3 b = blur2D(TexCoord, adaptiveRadius);
            vec3 sharp = unsharp(orig, b, adaptiveGain);

            float mixAmount = a * (0.35 + 0.65 * centerW);
            vec3 outc = mix(orig, sharp, clamp(mixAmount, 0.0, 1.0));
            FragColor = vec4(outc, 1.0);
        }
    )";

    return compileAndLinkShader(MYOPIA, commonVertexSource(), fs);
}


bool ShaderManager::createHyperopiaShader()
{
    // Asistiv: hipermetropie => sharpen controlat de SPH pozitiv (SPH > 0)
    const char* fs = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;
        uniform float dioptriiLeft;
        uniform float dioptriiRight;

        float amount01(float sphPos) { return clamp(sphPos / 4.0, 0.0, 1.0); }

        float radiusPx(float sphPos)
        {
            float a = amount01(sphPos);
            return mix(0.8, 3.2, a);
        }

        float gain(float sphPos)
        {
            float a = amount01(sphPos);
            return mix(0.8, 2.4, a);
        }

        vec3 blur9(vec2 uv, vec2 dir, float rPx)
        {
            float r = max(rPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = dir * uTexelSize * r;

            float w0 = 0.227027;
            float w1 = 0.1945946;
            float w2 = 0.1216216;
            float w3 = 0.054054;
            float w4 = 0.016216;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv + stepUV * 4.0).rgb * w4;
            c += texture(screenTexture, uv - stepUV * 4.0).rgb * w4;
            return c;
        }

        vec3 blur2D(vec2 uv, float rPx)
        {
            vec3 bx = blur9(uv, vec2(1.0, 0.0), rPx);
            vec3 by = blur9(uv, vec2(0.0, 1.0), rPx);
            return mix(bx, by, 0.5);
        }

        vec3 unsharp(vec3 orig, vec3 blur, float g)
        {
            vec3 d = orig - blur;
            d = clamp(d, vec3(-0.35), vec3(0.35));
            return clamp(orig + d * g, 0.0, 1.0);
        }

       void main()
       {
           float sph = (TexCoord.x < 0.5) ? dioptriiLeft : dioptriiRight;
           float sphPos = max(sph, 0.0);
           float a = amount01(sphPos);
       
           vec3 orig = texture(screenTexture, TexCoord).rgb;
           if (a <= 0.0005) {
               FragColor = vec4(orig, 1.0);
               return;
           }
       
           // NEAR ZONE = jos (TexCoord.y ≈ 0), FAR ZONE = sus (TexCoord.y ≈ 1)
           float nearFactor = 1.0 - smoothstep(0.15, 0.75, TexCoord.y);
           
           // Mai mult sharpen în zona near (jos), mai puțin în far (sus)
           float adaptiveRadius = mix(0.4, radiusPx(sphPos), nearFactor);
           float adaptiveGain = mix(0.2, gain(sphPos), nearFactor);
       
           vec3 b = blur2D(TexCoord, adaptiveRadius);
           vec3 sharp = unsharp(orig, b, adaptiveGain);
           
           float mixAmount = a * (0.4 + 0.6 * nearFactor); // mai intens jos
           vec3 outc = mix(orig, sharp, mixAmount);
           FragColor = vec4(outc, 1.0);
       }
    )";
    return compileAndLinkShader(HYPEROPIA, commonVertexSource(), fs);
}

bool ShaderManager::createAstigmatismShader()
{
    // Asistiv: anisotropic unsharp controlat de |CYL| + AXIS
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2  uTexelSize;

        // Parametri de control pentru astigmatism per ochi
        uniform float leftAxisDeg;
        uniform float leftCylAbs;
        uniform float rightAxisDeg;
        uniform float rightCylAbs;

        // Blur directional
        vec3 blurAxis(vec2 uv, vec2 axisDir, float radiusPx) 
        {
            // Daca raza e foarte mica, se poate evita sampling-ul suplimentar (optimizare)
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            // Pasul de sample e proportional cu raza, pentru efect mai consistent la rezolutii diferite
            vec2 stepUV = axisDir * uTexelSize * r;

            // Coeficienti pentru kernel-ul de blur (normalizat)
            float w0 = 0.30;
            float w1 = 0.20;
            float w2 = 0.12;
            float w3 = 0.06;

            // Se acumuleaza mostrele cu ponderile corespunzatoare
            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            return c / (w0 + 2.0*(w1+w2+w3));
        }

        // Mapping vizual: 0..3D -> 0..1
        float cylToStrength(float cylAbs) { return clamp(cylAbs / 3.0, 0.0, 1.0); }

        // Sharpening directional 
        vec3 sharpenAxis(vec2 uv, vec2 axisDir, float strength)
        {
            if (strength < 0.01) return texture(screenTexture, uv).rgb;
            
            // Blur pe axă pentru a extrage detalii
            vec3 blur = blurAxis(uv, axisDir, strength * 2.5);
            vec3 orig = texture(screenTexture, uv).rgb;
            
            // Detail = diferență
            vec3 detail = orig - blur;
            detail = clamp(detail, vec3(-0.30), vec3(0.30));
            
            // Aplică detail doar pe direcția axei (anisotropic)
            return clamp(orig + detail * strength * 1.5, 0.0, 1.0);
        }

        void main() 
        {
            float aL = radians(leftAxisDeg);
            float aR = radians(rightAxisDeg);
        
            vec2 axisL = vec2(cos(aL), sin(aL));
            vec2 axisR = vec2(cos(aR), sin(aR));
        
            float sL = cylToStrength(leftCylAbs);
            float sR = cylToStrength(rightCylAbs);
        
            // Sharpen pe axa principală + mai puțin pe perpendiculară
            vec2 axisL_perp = vec2(-axisL.y, axisL.x);
            vec2 axisR_perp = vec2(-axisR.y, axisR.x);
        
            vec3 cL = mix(
                sharpenAxis(TexCoord, axisL_perp, sL * 0.4),  // perpendicular mai slab
                sharpenAxis(TexCoord, axisL, sL),             // principal puternic
                0.7
            );
            
            vec3 cR = mix(
                sharpenAxis(TexCoord, axisR_perp, sR * 0.4),
                sharpenAxis(TexCoord, axisR, sR),
                0.7
            );
        
            bool isLeft = (TexCoord.x < 0.5);
            vec3 outc = isLeft ? cL : cR;
            FragColor = vec4(outc, 1.0);
        }
    )";
    return compileAndLinkShader(ASTIGMATISM, commonVertexSource(), fragmentSource);
}

bool ShaderManager::createPresbyopiaShader()
{
    // Asistiv: sharpen progresiv in near-zone (jos), controlat de ADD.
    // transitionWidth si presbyopiaModel controleaza "cat de abrupt" intra corectia.
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;

        uniform float addLeft;
        uniform float addRight;

        uniform float nearZoneBottom;   // 0..0.45
        uniform float nearZoneTop;      // 0.55..1.0
        uniform float transitionWidth;  // 0.05..0.45
        uniform int presbyopiaModel;    // 0=curba(pow), 1=latime(width)

        float addToStrength(float addD)
        {
            return clamp(addD / 3.0, 0.0, 1.0);
        }

        float addToRadiusPx(float addD, float zoneFactor)
        {
            float baseStrength = addToStrength(addD);
            return mix(0.6, 3.2, baseStrength * zoneFactor);
        }

        float addToGain(float addD, float zoneFactor)
        {
            float baseStrength = addToStrength(addD);
            return mix(0.25, 1.80, baseStrength * zoneFactor);
        }

        vec3 gaussianBlur9(vec2 uv, vec2 dir, float radiusPx)
        {
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = dir * uTexelSize * r;

            float w0 = 0.227027;
            float w1 = 0.1945946;
            float w2 = 0.1216216;
            float w3 = 0.054054;
            float w4 = 0.016216;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv + stepUV * 4.0).rgb * w4;
            c += texture(screenTexture, uv - stepUV * 4.0).rgb * w4;
            return c;
        }

        vec3 blur2D(vec2 uv, float radiusPx)
        {
            vec3 bx = gaussianBlur9(uv, vec2(1.0, 0.0), radiusPx);
            vec3 by = gaussianBlur9(uv, vec2(0.0, 1.0), radiusPx);
            return mix(bx, by, 0.5);
        }

        vec3 unsharp(vec3 orig, vec3 blur, float gain)
        {
            vec3 detail = orig - blur;
            detail = clamp(detail, vec3(-0.30), vec3(0.30));
            return clamp(orig + detail * gain, 0.0, 1.0);
        }

        float progressiveZone(float y)
        {
            float nb = clamp(nearZoneBottom, 0.0, 0.45);
            float nt = clamp(nearZoneTop, 0.00, 1.0); // original 0.55 primul nr
            nt = max(nt, nb + 1e-3);

            float t = clamp((y - nb) / (nt - nb), 0.0, 1.0); // 0..1
            float w = clamp(transitionWidth, 0.00, 0.45);   // original 0.05 primul nr
            float wNorm = clamp(w / (nt - nb), 0.05, 1.0); 

            // 0 = distance (sus), 1 = near (jos)
            if (presbyopiaModel == 1)
            {
                // control mai direct al latimii "benzii" de tranzitie
                float t2 = clamp((t - 0.5) / wNorm + 0.5, 0.0, 1.0);
                return 1.0 - smoothstep(0.0, 1.0, t2);
            }

            // curba (pow): mai "naturala" cand se misca privirea in jos
            float base = 1.0 - smoothstep(0.0, 1.0, t);
            float expv = mix(2.6, 0.85, wNorm); // w mic => mai abrupt, w mare => mai lin
            return pow(base, expv);
        }

        void main()
        {
            float addAvg = (addLeft + addRight) * 0.5;
            float baseStrength = addToStrength(addAvg);

            vec3 orig = texture(screenTexture, TexCoord).rgb;
            if (baseStrength <= 0.005)
            {
                FragColor = vec4(orig, 1.0);
                return;
            }

            float zoneFactor = progressiveZone(TexCoord.y);
            if (zoneFactor <= 0.01)
            {
                FragColor = vec4(orig, 1.0);
                return;
            }

            float radius = addToRadiusPx(addAvg, zoneFactor);
            float g = addToGain(addAvg, zoneFactor);

            vec3 blur = blur2D(TexCoord, radius);
            vec3 sharp = unsharp(orig, blur, g);

            float mixAmount = clamp(baseStrength * zoneFactor, 0.0, 1.0);
            vec3 outc = mix(orig, sharp, mixAmount);
            FragColor = vec4(outc, 1.0);
        }
    )";

    return compileAndLinkShader(PRESBYOPIA, commonVertexSource(), fragmentSource);
}


bool ShaderManager::createMacularAidShader()
{
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;

        // Parametri de control pentru "ajutor macular" (claritate/contrast)
        // 0..2 (aprox), gamma 0.5...2
        uniform float macContrast;
        uniform float macSharpen;
        uniform float macEdge;
        uniform float macGamma;
        uniform float macSaturation;

        // Functie pentru a calcula luma (perceptia de luminozitate) 
        // a unei culori, folosind coeficienti standard
        float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

        // Ajustare saturatie: se amesteca intre o versiune "gri" (luma) si culoarea originala, in functie de saturatie
        vec3 satAdjust(vec3 c, float s) 
        {
            float y = luma(c);
            return mix(vec3(y), c, s);
        }

        // Blur simplu 5x5 (pixel central + 4 directii) pentru a obtine o 
        // versiune "mai blurata" a imaginii, folosita in unsharp mask
        vec3 blur5(vec2 uv) 
        {
            // blur mic, stabil
            vec2 t = uTexelSize;
            vec3 c = texture(screenTexture, uv).rgb * 0.4;
            c += texture(screenTexture, uv + vec2(t.x, 0)).rgb * 0.15;
            c += texture(screenTexture, uv + vec2(-t.x, 0)).rgb * 0.15;
            c += texture(screenTexture, uv + vec2(0, t.y)).rgb * 0.15;
            c += texture(screenTexture, uv + vec2(0, -t.y)).rgb * 0.15;
            return c;
        }

        // Filtru Sobel pentru detectie de margini, folosind luma pentru a obtine un contrast mai puternic al marginilor
        float sobel(vec2 uv) 
        {
            vec2 t = uTexelSize;
            float tl = luma(texture(screenTexture, uv + vec2(-t.x, t.y)).rgb);
            float l = luma(texture(screenTexture, uv + vec2(-t.x, 0)).rgb);
            float bl = luma(texture(screenTexture, uv + vec2(-t.x, -t.y)).rgb);
            float t0  = luma(texture(screenTexture, uv + vec2(0, t.y)).rgb);
            float b0  = luma(texture(screenTexture, uv + vec2(0, -t.y)).rgb);
            float tr = luma(texture(screenTexture, uv + vec2(t.x, t.y)).rgb);
            float r = luma(texture(screenTexture, uv + vec2(t.x, 0)).rgb);
            float br = luma(texture(screenTexture, uv + vec2(t.x, -t.y)).rgb);
            
            // Gradient Sobel: gx si gy
            float gx = -tl - 2.0*l - bl + tr + 2.0*r + br;
            float gy = -bl - 2.0*b0 - br + tl + 2.0*t0 + tr;
            
            return sqrt(gx*gx + gy*gy);
        }

        // Ajustare contrast: se scaleaza diferenta fata de 0.5 (gri median) in functie de contrast, apoi se adauga inapoi
        vec3 applyContrast(vec3 c, float k) 
        {
            // k ~ 1 => normal; k > 1 => contrast mai mare
            c = clamp(c, 0.0, 1.0);
            return clamp((c - 0.5) * k + 0.5, 0.0, 1.0);
        }

        void main() 
        {
            vec3 orig = texture(screenTexture, TexCoord).rgb;
            
            // Se limiteaza parametrii pentru a evita efecte vizuale prea puternice sau instabilitate
            float cK = clamp(macContrast, 0.5, 2.5);
            float sh = clamp(macSharpen, 0.0, 2.5);
            float ed = clamp(macEdge, 0.0, 2.5);
            float gm = clamp(macGamma, 0.1, 2.2);
            float st = clamp(macSaturation, 0.0, 2.0);

            // 1) unsharp mask 
            vec3 b = blur5(TexCoord);
            vec3 detail = orig - b;
            vec3 outc = orig + detail * (0.7 * sh);

            // 2) edge boost (sobel)
            float e = sobel(TexCoord);
            outc += vec3(e) * (ed * 0.08);

            // 3) contrast + gamma
            outc = applyContrast(outc, cK);
            outc = pow(clamp(outc, 0.0, 1.0), vec3(1.0/gm));

            // 4) saturatie
            outc = satAdjust(outc, st);

            FragColor = vec4(clamp(outc, 0.0, 1.0), 1.0);
        }
    )";
    return compileAndLinkShader(MACULAR_AID, commonVertexSource(), fragmentSource);
}

bool ShaderManager::createColorBlindShader()
{
    // Corectie daltonism: daltonize (LMS) + mix cu originalul (severity).
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform int colorBlindType;        // 0 protan, 1 deutan, 2 tritan
        uniform float colorBlindSeverity;  // 0..1

        mat3 rgb2lms()
        {
            return mat3(
                17.8824,   43.5161,  4.11935,
                3.45565,   27.1554,  3.86714,
                0.0299566, 0.184309, 1.46709
            );
        }

        mat3 lms2rgb()
        {
            return mat3(
                 0.0809444479,   -0.130504409,    0.116721066,
                -0.0102485335,    0.0540193266,  -0.113614708,
                -0.000365296938, -0.00412161469,  0.693511405
            );
        }

        // Matrici de corectie Vienot
        mat3 simProtan()
        {
            return mat3(
                0.0, 1.05118294, -0.05116099,
                0.0, 1.0,         0.0,
                0.0, 0.0,         1.0
            );
        }

        mat3 simDeutan()
        {
            return mat3(
                1.0,       0.0, 0.0,
                0.9513092, 0.0, 0.04866992,
                0.0,       0.0, 1.0
            );
        }

        mat3 simTritan()
        {
            return mat3(
                1.0,         0.0,        0.0,
                0.0,         1.0,        0.0,
                -0.86744736, 1.86727089, 0.0
            );
        }

        vec3 daltonize(vec3 rgb, int t)
        {
            mat3 A = rgb2lms();
            mat3 B = lms2rgb();

            vec3 lms = A * rgb;

            mat3 S = simProtan();
            if (t == 1) S = simDeutan();
            else if (t == 2) S = simTritan();

            vec3 lmsSim = S * lms;
            vec3 rgbSim = B * lmsSim;

            vec3 err = rgb - rgbSim;

            // redistribuire eroare (pragmatic)
            mat3 corr = mat3(
                0.0, 0.0, 0.0,
                0.7, 1.0, 0.0,
                0.7, 0.0, 1.0
            );

            vec3 outc = rgb + corr * err;
            return clamp(outc, 0.0, 1.0);
        }

        void main()
        {
            vec3 c = texture(screenTexture, TexCoord).rgb;
            float s = clamp(colorBlindSeverity, 0.0, 1.0);

            vec3 d = daltonize(c, colorBlindType);
            vec3 outc = mix(c, d, s);

            FragColor = vec4(outc, 1.0);
        }
    )";

    bool ok = compileAndLinkShader(COLORBLIND_PROTAN, commonVertexSource(), fragmentSource);

    // Deoarece logica de simulare e aceeasi pentru toate cele 3 tipuri, 
    // putem reutiliza acelasi shader pentru deutanopie si tritanopie, 
    // controland doar uniformul "colorBlindType"
    // Astfel, se economisesc resurse si se evita duplicarea codului
    if (ok)
    {
        shaderPrograms[COLORBLIND_DEUTAN] = shaderPrograms[COLORBLIND_PROTAN];
        shaderPrograms[COLORBLIND_TRITAN] = shaderPrograms[COLORBLIND_PROTAN];
    }
    return ok;
}

bool ShaderManager::createStrabismusPrismShader()
{
    // Corectie strabism: compensam deplasarea (shift invers).
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;

        uniform float strabismusAngle;
        uniform float strabismusOffsetPx;
        uniform float strabismusMix;

        uniform float prismX;
        uniform float prismY;
        uniform float prismScalePx;

        void main()
        {
            vec2 offUv = vec2(0.0);

            if (abs(prismX) > 0.0001 || abs(prismY) > 0.0001)
            {
                vec2 prismPx = vec2(prismX, prismY) * max(prismScalePx, 0.0);
                offUv = prismPx * uTexelSize;
            }
            else
            {
                float a = radians(strabismusAngle);
                vec2 dir = vec2(cos(a), sin(a));
                offUv = dir * uTexelSize * max(strabismusOffsetPx, 0.0);
            }

            vec3 base = texture(screenTexture, TexCoord).rgb;
            vec3 shifted = texture(screenTexture, TexCoord - offUv).rgb;

            float m = clamp(strabismusMix, 0.0, 1.0);
            vec3 outc = mix(base, shifted, m);

            FragColor = vec4(outc, 1.0);
        }
    )";
    return compileAndLinkShader(STRABISMUS, commonVertexSource(), fragmentSource);
}

bool ShaderManager::createCataractShader()
{
    // Asistiv: cataracta reduce contrastul si introduce dominanta galbena.
    // Corectia de mai jos incearca sa recupereze contrastul + white balance + un sharpen moderat.
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;
        uniform float cataractSeverity; // 0..1

        float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

        vec3 gaussianBlur9(vec2 uv, vec2 dir, float radiusPx)
        {
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = dir * uTexelSize * r;

            float w0 = 0.227027;
            float w1 = 0.1945946;
            float w2 = 0.1216216;
            float w3 = 0.054054;
            float w4 = 0.016216;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv + stepUV * 4.0).rgb * w4;
            c += texture(screenTexture, uv - stepUV * 4.0).rgb * w4;
            return c;
        }

        vec3 blur2D(vec2 uv, float radiusPx)
        {
            vec3 bx = gaussianBlur9(uv, vec2(1.0, 0.0), radiusPx);
            vec3 by = gaussianBlur9(uv, vec2(0.0, 1.0), radiusPx);
            return mix(bx, by, 0.5);
        }

        vec3 unsharp(vec3 orig, vec3 blur, float gain)
        {
            vec3 detail = orig - blur;
            detail = clamp(detail, vec3(-0.25), vec3(0.25));
            return clamp(orig + detail * gain, 0.0, 1.0);
        }

        void main()
        {
            vec3 c = texture(screenTexture, TexCoord).rgb;
            float s = clamp(cataractSeverity, 0.0, 1.0);

            // 1) White balance: reduce yellow (R/G down), B up
            vec3 wb = vec3(1.0 - 0.10 * s, 1.0 - 0.06 * s, 1.0 + 0.10 * s);
            vec3 outc = clamp(c * wb, 0.0, 1.0);

            // 2) Contrast
            float contrast = mix(1.0, 1.55, s);
            outc = clamp((outc - 0.5) * contrast + 0.5, 0.0, 1.0);

            // 3) Dehaze-ish: ridicam umbrele putin (compensare scattering)
            float lum = luma(outc);
            float lift = mix(0.0, 0.14, s);
            outc = clamp(outc + lift * (1.0 - lum), 0.0, 1.0);

            // 4) Sharpen moderat
            float radius = mix(0.8, 2.6, s);
            float gain = mix(0.15, 1.25, s);
            vec3 b = blur2D(TexCoord, radius);
            outc = unsharp(outc, b, gain);

            FragColor = vec4(outc, 1.0);
        }
    )";

    return compileAndLinkShader(CATARACT, commonVertexSource(), fragmentSource);
}


bool ShaderManager::createGlaucomaShader()
{
    // Asistiv: amplificam periferia (brightness/contrast + edge), controlat de severitate + tunnelVision.
    const char* fragmentSource = R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;

        uniform float glaucomaSeverity;
        uniform float tunnelVision;

        vec3 sampleTex(vec2 uv) { return texture(screenTexture, uv).rgb; }

        vec3 edge3x3(vec2 uv)
        {
            float dx[9] = float[9](
                -1, 0, 1,
                -2, 0, 2,
                -1, 0, 1
            );
            float dy[9] = float[9](
                -1, -2, -1,
                 0,  0,  0,
                 1,  2,  1
            );

            vec2 o[9] = vec2[9](
                vec2(-1,-1), vec2(0,-1), vec2(1,-1),
                vec2(-1, 0), vec2(0, 0), vec2(1, 0),
                vec2(-1, 1), vec2(0, 1), vec2(1, 1)
            );

            float gx = 0.0;
            float gy = 0.0;

            for (int i=0;i<9;i++)
            {
                vec3 c = sampleTex(uv + o[i] * uTexelSize);
                float l = dot(c, vec3(0.2126, 0.7152, 0.0722));
                gx += l * dx[i];
                gy += l * dy[i];
            }

            float g = clamp(sqrt(gx*gx + gy*gy), 0.0, 1.0);
            return vec3(g);
        }

        void main()
        {
            vec3 c = sampleTex(TexCoord);
            float s = clamp(glaucomaSeverity, 0.0, 1.0);
        
            vec2 center = vec2(0.5);
            float dist = distance(TexCoord, center);
        
            float start = mix(0.25, 0.10, clamp(tunnelVision, 0.0, 1.0));
            float per = smoothstep(start, 0.70, dist);
        
            // 1) Brightness boost periferie
            float bright = mix(0.0, 0.25, s) * per;
            vec3 outc = clamp(c + bright, 0.0, 1.0);
        
            // 2) Contrast mai agresiv
            float contr = mix(1.0, 1.50, s * per); // mai mult contrast
            outc = clamp((outc - 0.5) * contr + 0.5, 0.0, 1.0);
        
            // 3) Saturație crescută (compensare culoare slabă)
            float luma = dot(outc, vec3(0.2126, 0.7152, 0.0722));
            outc = mix(vec3(luma), outc, 1.0 + s * per * 0.4);
        
            // 4) Edge boost (mai agresiv)
            vec3 e = edge3x3(TexCoord);
            float edgeAmt = mix(0.0, 0.35, s) * per; // mai mult edge
            outc = clamp(outc + e * edgeAmt, 0.0, 1.0);
        
            FragColor = vec4(outc, 1.0);
        }
    )";
    return compileAndLinkShader(GLAUCOMA, commonVertexSource(), fragmentSource);
}

bool ShaderManager::createRxCombinedShader()
{
    // MSVC are limita pentru string literal foarte lung (C2026).
    // Spargem shader-ul in bucati si le concatenam in std::string.
    std::string fs = std::string(R"(
        #version 330 core
        in vec2 TexCoord;
        out vec4 FragColor;

        uniform sampler2D screenTexture;
        uniform vec2 uTexelSize;

        // RX complet
        uniform float rxLeftSph,  rxRightSph, enableSPH;
        uniform float rxLeftCyl,  rxRightCyl, enableCYL;
        uniform float rxLeftAxis, rxRightAxis;
        uniform float rxLeftAdd,  rxRightAdd, enableADD;
        // Prezbitism: zona near (jos) + model de tranzitie
        uniform float nearZoneBottom;
        uniform float nearZoneTop;
        uniform float transitionWidth;
        uniform int presbyopiaModel;
        vec3 cachedBlur = vec3(0.0);
        float cachedRadius = -1.0;

        // Strabism (fallback vechi)
        uniform float strabismusAngle;
        uniform float strabismusOffsetPx;
        uniform float strabismusMix;

        // PRISM (nou)
        uniform float prismX;
        uniform float prismY;
        uniform float prismScalePx;

        // Ajutor degenerare maculara peste reteta completa
        uniform float macContrast;
        uniform float macSharpen;
        uniform float macEdge;
        uniform float macGamma;
        uniform float macSaturation;
        uniform float macEnable;

        // Optiuni suplimentare (peste RX_COMBINED)
        uniform int colorBlindType;       // -1 = fara daltonism
        uniform float colorBlindSeverity; // 0..1
        uniform float cataractSeverity;   // 0..1
        uniform float glaucomaSeverity;   // 0..1
        uniform float tunnelVision;       // 0..1

        // ---------------- Utilitare ----------------
        float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

        vec3 satAdjust(vec3 c, float s)
        {
            float y = luma(c);
            return mix(vec3(y), c, s);
        }

        // Prototype (GLSL): folosim functii definite mai jos
        vec3 blur2D(vec2 uv, float rPx);
        vec3 unsharp(vec3 orig, vec3 blur, float gain);
        float sobel(vec2 uv);

        // ---------------- Daltonism (asistiv) ----------------

        mat3 rgb2lms()
        {
            return mat3(
                17.8824, 43.5161, 4.11935,
                3.45565, 27.1554, 3.86714,
                0.0299566, 0.184309, 1.46709
            );
        }

        mat3 lms2rgb()
        {
            return mat3(
                 0.0809444479, -0.130504409,  0.116721066,
                -0.0102485335,  0.0540193266, -0.113614708,
                -0.000365296938, -0.00412161469,  0.693511405
            );
        }

        mat3 simProtan()
        {
            return mat3(
                0.0, 2.02344, -2.52581,
                0.0, 1.0,      0.0,
                0.0, 0.0,      1.0
            );
        }

        mat3 simDeutan()
        {
            return mat3(
                1.0, 0.0,      0.0,
                0.494207, 0.0, 1.24827,
                0.0, 0.0,      1.0
            );
        }

        mat3 simTritan()
        {
            return mat3(
                1.0, 0.0, 0.0,
                0.0, 1.0, 0.0,
               -0.395913, 0.801109, 0.0
            );
        }

        vec3 daltonize(vec3 rgb, int t)
        {
            mat3 A = rgb2lms();
            mat3 B = lms2rgb();

            vec3 lms = A * rgb;
            mat3 S = simProtan();
            if (t == 1) S = simDeutan();
            else if (t == 2) S = simTritan();

            vec3 lmsSim = S * lms;
            vec3 rgbSim = B * lmsSim;

            vec3 err = rgb - rgbSim;

            // Redistribuire pragmatica a erorii in canale mai vizibile
            mat3 corr = mat3(
                0.0, 0.0, 0.0,
                0.7, 1.0, 0.0,
                0.7, 0.0, 1.0
            );

            return clamp(rgb + corr * err, 0.0, 1.0);
        }

        vec3 applyDaltonismAssist(vec3 c)
        {
            if (colorBlindType < 0) return c;
            float s = clamp(colorBlindSeverity, 0.0, 1.0);
            if (s < 0.0005) return c;
            vec3 d = daltonize(c, colorBlindType);
            return mix(c, d, s);
        }

        // ---------------- Cataracta (asistiv) ----------------
        vec3 applyCataractAssist(vec3 c, vec2 uv)
        {
            float s = clamp(cataractSeverity, 0.0, 1.0);
            if (s < 0.0005) return c;

            // White balance: reduce galben (R/G down, B up)
            vec3 wb = vec3(1.0 - 0.10*s, 1.0 - 0.06*s, 1.0 + 0.10*s);
            c = clamp(c * wb, 0.0, 1.0);

            // Contrast
            float contrast = mix(1.0, 1.55, s);
            c = clamp((c - 0.5) * contrast + 0.5, 0.0, 1.0);

            // Lift umbre (dehaze-ish)
            float lum = luma(c);
            float lift = mix(0.0, 0.14, s);
            c = clamp(c + lift * (1.0 - lum), 0.0, 1.0);

            // Sharpen moderat (folosim blur din textura ca proxy)
            float radius = mix(0.8, 2.6, s);
            float g = mix(0.12, 1.10, s);
            vec3 b = blur2D(uv, radius);
            return unsharp(c, b, g);
        }

        // ---------------- Glaucom (asistiv) ----------------
        vec3 applyGlaucomaAssist(vec3 c, vec2 uv)
        {
            float s = clamp(glaucomaSeverity, 0.0, 1.0);
            if (s < 0.0005) return c;

            vec2 center = vec2(0.5);
            float dist = distance(uv, center);

            float start = mix(0.25, 0.10, clamp(tunnelVision, 0.0, 1.0));
            float per = smoothstep(start, 0.70, dist); // 0 centru, 1 periferie

            float bright = mix(0.0, 0.22, s) * per;
            float contr  = mix(1.0, 1.35, s * per);

            c = clamp(c + bright, 0.0, 1.0);
            c = clamp((c - 0.5) * contr + 0.5, 0.0, 1.0);

            float e = sobel(uv);
            float edgeAmt = mix(0.0, 0.28, s) * per;
            c = clamp(c + vec3(e) * edgeAmt, 0.0, 1.0);

            return c;
        }

        vec3 blur9(vec2 uv, vec2 dir, float radiusPx)
        {
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = dir * uTexelSize * r;

            float w0 = 0.227027;
            float w1 = 0.1945946;
            float w2 = 0.1216216;
            float w3 = 0.054054;
            float w4 = 0.016216;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv + stepUV * 4.0).rgb * w4;
            c += texture(screenTexture, uv - stepUV * 4.0).rgb * w4;
            return c;
        }

        vec3 blur2D(vec2 uv, float rPx)
        {
            vec3 bx = blur9(uv, vec2(1.0, 0.0), rPx);
            vec3 by = blur9(uv, vec2(0.0, 1.0), rPx);
            return mix(bx, by, 0.5);
        }

        vec3 unsharp(vec3 orig, vec3 blur, float gain)
        {
            vec3 d = orig - blur;
            d = clamp(d, vec3(-0.30), vec3(0.30));
            return clamp(orig + d * gain, 0.0, 1.0);
        }

        vec3 blurAxis7(vec2 uv, vec2 axisDir, float radiusPx)
        {
            float r = max(radiusPx, 0.0);
            if (r < 0.25) return texture(screenTexture, uv).rgb;

            vec2 stepUV = normalize(axisDir) * uTexelSize * r;

            float w0 = 0.34;
            float w1 = 0.22;
            float w2 = 0.12;
            float w3 = 0.06;

            vec3 c = texture(screenTexture, uv).rgb * w0;
            c += texture(screenTexture, uv + stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv - stepUV * 1.0).rgb * w1;
            c += texture(screenTexture, uv + stepUV * 2.0).rgb * w2;
            c += texture(screenTexture, uv - stepUV * 2.0).rgb * w2;
)") + R"(            c += texture(screenTexture, uv + stepUV * 3.0).rgb * w3;
            c += texture(screenTexture, uv - stepUV * 3.0).rgb * w3;

            return c / (w0 + 2.0*(w1+w2+w3));
        }

        vec3 anisotropicUnsharp(vec3 orig, vec3 blurAxis, vec3 blurPerp, float gainAxis, float gainPerp)
        {
            vec3 dA = orig - blurAxis;
            vec3 dP = orig - blurPerp;

            dA = clamp(dA, vec3(-0.35), vec3(0.35));
            dP = clamp(dP, vec3(-0.35), vec3(0.35));

            return clamp(orig + dA * gainAxis + dP * gainPerp, 0.0, 1.0);
        }

        float amount01(float x, float maxD) { return clamp(x / maxD, 0.0, 1.0); }

        // --------- Degenerare maculara (pe culoarea deja corectata) ----------
        float sobel(vec2 uv)
        {
            float tl = luma(texture(screenTexture, uv + vec2(-uTexelSize.x,  uTexelSize.y)).rgb);
            float t0 = luma(texture(screenTexture, uv + vec2( 0.0,          uTexelSize.y)).rgb);
            float tr = luma(texture(screenTexture, uv + vec2( uTexelSize.x,  uTexelSize.y)).rgb);

            float l  = luma(texture(screenTexture, uv + vec2(-uTexelSize.x,  0.0)).rgb);
            float r  = luma(texture(screenTexture, uv + vec2( uTexelSize.x,  0.0)).rgb);

            float bl = luma(texture(screenTexture, uv + vec2(-uTexelSize.x, -uTexelSize.y)).rgb);
            float b0 = luma(texture(screenTexture, uv + vec2( 0.0,         -uTexelSize.y)).rgb);
            float br = luma(texture(screenTexture, uv + vec2( uTexelSize.x, -uTexelSize.y)).rgb);

            float gx = -tl - 2.0*l - bl + tr + 2.0*r + br;
            float gy = -bl - 2.0*b0 - br + tl + 2.0*t0 + tr;
            return sqrt(gx*gx + gy*gy);
        }

        vec3 applyContrast(vec3 c, float k)
        {
            c = clamp(c, 0.0, 1.0);
            return clamp((c - 0.5) * k + 0.5, 0.0, 1.0);
        }

        vec3 applyMacularAid(vec3 inColor, vec2 uv)
        {
            if (macEnable < 0.5) return inColor;

            float cK = clamp(macContrast, 0.5, 2.5);
            float sh = clamp(macSharpen, 0.0, 2.5);
            float ed = clamp(macEdge, 0.0, 2.5);
            float gm = clamp(macGamma, 0.1, 2.2); // FIX 1/0
            float st = clamp(macSaturation, 0.0, 2.0);

            // unsharp (folosim blur din textura originală ca proxy)
            vec3 b = (texture(screenTexture, uv).rgb * 0.4
                   + texture(screenTexture, uv + vec2( uTexelSize.x, 0)).rgb * 0.15
                   + texture(screenTexture, uv + vec2(-uTexelSize.x, 0)).rgb * 0.15
                   + texture(screenTexture, uv + vec2(0,  uTexelSize.y)).rgb * 0.15
                   + texture(screenTexture, uv + vec2(0, -uTexelSize.y)).rgb * 0.15);

            vec3 detail = inColor - b;
            vec3 outc = inColor + detail * (0.7 * sh);

            // edge boost
            float e = sobel(uv);
            outc += vec3(e) * (ed * 0.08);

            // contrast + gamma
            outc = applyContrast(outc, cK);
            outc = pow(clamp(outc, 0.0, 1.0), vec3(1.0 / gm));

            // saturatie
            outc = satAdjust(outc, st);

            return clamp(outc, 0.0, 1.0);
        }

        // Funcție helper pentru blur cu cache
        vec3 getBlur(vec2 uv, float radius)
        {
            if (abs(radius - cachedRadius) < 0.1 && cachedRadius > 0.0)
                return cachedBlur; // refolosește blur-ul
            cachedBlur = blur2D(uv, radius);
            cachedRadius = radius;
            return cachedBlur;
        }

        // Helper pentru zone progresive (folosit de ADD)
        float computeProgressiveZone(float y, float nearBottom, float nearTop)
        {
            nearTop = max(nearTop, nearBottom + 1e-3);

            float t = clamp((y - nearBottom) / (nearTop - nearBottom), 0.0, 1.0);

            float w = clamp(transitionWidth, 0.05, 0.45);
            float wNorm = clamp(w / (nearTop - nearBottom), 0.05, 1.0);

            if (presbyopiaModel == 1)
            {
                float t2 = clamp((t - 0.5) / wNorm + 0.5, 0.0, 1.0);
                return 1.0 - smoothstep(0.0, 1.0, t2);
            }

            float base = 1.0 - smoothstep(0.0, 1.0, t);
            float expv = mix(2.6, 0.85, wNorm);
            return pow(base, expv);
        }

        // --------- Baza pentru reteta completa ----------
        vec3 processAt(vec2 uv)
        {
            bool isLeft = (uv.x < 0.5);
            float sph  = isLeft ? rxLeftSph  : rxRightSph;
            float cyl  = isLeft ? rxLeftCyl  : rxRightCyl;
            float axis = isLeft ? rxLeftAxis : rxRightAxis;
            float add  = isLeft ? rxLeftAdd  : rxRightAdd;

            vec3 orig = texture(screenTexture, uv).rgb;
            vec3 outc = orig;

            // SPH: asistiv
            if(enableSPH > 0.5)
            {
                float sphAbs = abs(sph);
                float sSph = amount01(sphAbs, 6.0);
                if (sSph > 0.0005)
                {
                    // IMPROVED: Gradient centru-margine pentru miopie/hipermetropie
                    vec2 center = vec2(0.5);
                    float dist = length(uv - center);
                    
                    // Miopie: sharpen mai mult în centru
                    // Hipermetropie: sharpen mai mult jos (near)
                    float nb0 = clamp(nearZoneBottom, 0.0, 0.45);
                    float nt0 = clamp(nearZoneTop, 0.55, 1.0);
                    nt0 = max(nt0, nb0 + 1e-3);

                    float centerFactor = 1.0 - smoothstep(0.0, 0.6, dist); // miopie: centru
                    float nearFactor = computeProgressiveZone(uv.y, nb0, nt0); // hiper: jos
                    float spatialFactor = (sph < 0.0) ? centerFactor : nearFactor;

                    float radius = mix(0.9, 4.2, sSph);
                    float gain   = mix(0.45, 2.6, sSph);

                    vec3 b = getBlur(uv, radius);
                    vec3 sh = unsharp(orig, b, gain);
                    float wSph = clamp(sSph * (0.35 + 0.65 * spatialFactor), 0.0, 1.0);
                    outc = mix(outc, sh, wSph);
                }
            }

            // CYL/AXIS: asistiv 
            if (enableCYL > 0.5) 
            {
                float cylAbs = abs(cyl);
                float sCyl = amount01(cylAbs, 3.0);
                if (sCyl > 0.0005) 
                {
                    float a = radians(axis);
                    vec2 axisDir = vec2(cos(a), sin(a));
                    vec2 perpDir = vec2(-axisDir.y, axisDir.x);

                    float radius = mix(1.2, 4.0, sCyl);
                    float gain = mix(0.35, 2.2, sCyl);

                    // Sharpen anizotropic (nu blur!)
                    vec3 bA = blurAxis7(uv, axisDir, radius);
                    vec3 bP = blurAxis7(uv, perpDir, radius);

                    vec3 detailA = orig - bA;
                    vec3 detailP = orig - bP;
                    detailA = clamp(detailA, vec3(-0.35), vec3(0.35));
                    detailP = clamp(detailP, vec3(-0.35), vec3(0.35));

                    vec3 sh = clamp(orig + detailA * gain * 1.00 + detailP * gain * 0.85, 0.0, 1.0);
                    outc = mix(outc, sh, sCyl);
                }
            }

            // ADD: asistiv
            if (enableADD > 0.5) 
            {
                float sAdd = amount01(max(add, 0.0), 3.0);
                if (sAdd > 0.0005) 
                {
                    // IMPROVED: Zone progresive (distance/intermediate/near)
                    float nb0 = clamp(nearZoneBottom, 0.0, 0.45);
                    float nt0 = clamp(nearZoneTop, 0.55, 1.0);
                    nt0 = max(nt0, nb0 + 1e-3);
                    float zoneFactor = computeProgressiveZone(uv.y, nb0, nt0);
                    
                    if (zoneFactor > 0.01) 
                    {
                        float radius = mix(0.8, 2.7, sAdd * zoneFactor);
)" + R"(                        float gain = mix(0.30, 1.60, sAdd * zoneFactor);
                        vec3 b = getBlur(uv, radius);
                        vec3 sh = unsharp(orig, b, gain);
                        outc = mix(outc, sh, clamp(sAdd * zoneFactor, 0.0, 1.0));
                    }
                }
            }

            // Macular aid peste rezultatul RX
            outc = applyMacularAid(outc, uv);
            // Optiuni suplimentare peste RX (se aplica doar daca severitatea > 0)
            outc = applyCataractAssist(outc, uv);
            outc = applyGlaucomaAssist(outc, uv);
            outc = applyDaltonismAssist(outc);
            return outc;
        }

        void main()
        {
            // offUv: PRISM dacă există, altfel angle/offset fallback
            vec2 offUv = vec2(0.0);
            if (abs(prismX) > 0.0001 || abs(prismY) > 0.0001)
            {
                vec2 prismPx = vec2(prismX, prismY) * max(prismScalePx, 0.0);
                offUv = prismPx * uTexelSize;
            }
            else
            {
                float a = radians(strabismusAngle);
                vec2 dir = vec2(cos(a), sin(a));
                offUv = dir * uTexelSize * max(strabismusOffsetPx, 0.0);
            }

            float m = clamp(strabismusMix, 0.0, 1.0);

            vec3 base = processAt(TexCoord);
            if (m < 0.0001)
            {
                FragColor = vec4(base, 1.0);
                return;
            }

            // Asistiv: compensare shift invers (TexCoord - offUv)
            vec3 shifted = processAt(TexCoord - offUv);

            vec3 outc = mix(base, shifted, m);
            FragColor = vec4(clamp(outc, 0.0, 1.0), 1.0);
        }
    )";

    return compileAndLinkShader(RX_COMBINED, commonVertexSource(), fs.c_str());
}


// ============================================================
// SETTERI
// ============================================================

// Functii pentru setare uniformuri in shader-ele curente
// Se verifica daca shader-ul e activ inainte de a seta uniformul, pentru a evita erori sau setari inutile
void ShaderManager::setFloat(const std::string& name, float value)
{
    if (!currentProgram) return;
    GLint loc = glGetUniformLocation(currentProgram, name.c_str());
    if (loc != -1) glUniform1f(loc, value);
}

void ShaderManager::setInt(const std::string& name, int value)
{
    if (!currentProgram) return;
    GLint loc = glGetUniformLocation(currentProgram, name.c_str());
    if (loc != -1) glUniform1i(loc, value);
}

void ShaderManager::setVec2(const std::string& name, float x, float y)
{
    if (!currentProgram) return;
    GLint loc = glGetUniformLocation(currentProgram, name.c_str());
    if (loc != -1) glUniform2f(loc, x, y);
}

void ShaderManager::setVec3(const std::string& name, float x, float y, float z)
{
    if (!currentProgram) return;
    GLint loc = glGetUniformLocation(currentProgram, name.c_str());
    if (loc != -1) glUniform3f(loc, x, y, z);
}

void ShaderManager::setBool(const std::string& name, bool value) { setInt(name, value ? 1 : 0); }

// Setteri specifici pentru fiecare efect, care seteaza uniformele corespunzatoare in shader-ul curent
void ShaderManager::setDioptrii(float leftSph, float rightSph)
{
    setFloat("dioptriiLeft", leftSph);
    setFloat("dioptriiRight", rightSph);
}

void ShaderManager::setAstigmatism(float axisDeg, float cylAbs) { setAstigmatismPerEye(axisDeg, cylAbs, axisDeg, cylAbs); }

void ShaderManager::setAstigmatismPerEye(float leftAxisDeg, float leftCylAbs, float rightAxisDeg, float rightCylAbs)
{
    setFloat("leftAxisDeg", leftAxisDeg);
    setFloat("leftCylAbs", leftCylAbs);
    setFloat("rightAxisDeg", rightAxisDeg);
    setFloat("rightCylAbs", rightCylAbs);
}

void ShaderManager::setAdd(float leftAdd, float rightAdd)
{
    setFloat("addLeft", leftAdd);
    setFloat("addRight", rightAdd);
}

void ShaderManager::setColorBlindType(int type) { setInt("colorBlindType", type); }

void ShaderManager::setColorBlindSeverity(float severity) { setFloat("colorBlindSeverity", severity); }

void ShaderManager::setPrism(float prismDelta, float baseDeg, float mix)
{
    setFloat("prismDelta", prismDelta);
    setFloat("prismBaseDeg", baseDeg);
    setFloat("prismMix", mix);
}

void ShaderManager::setPrismScalePx(float prismScalePx) { setFloat("prismScalePx", prismScalePx); }

void ShaderManager::setStrabismus(float angleDeg, float offsetPx, float mixFactor)
{
    setFloat("strabismusAngle", angleDeg);
    setFloat("strabismusOffsetPx", offsetPx);
    setFloat("strabismusMix", mixFactor);
}

void ShaderManager::setCataractSeverity(float severity) { setFloat("cataractSeverity", severity); }

void ShaderManager::setGlaucomaSeverity(float severity) { setFloat("glaucomaSeverity", severity); }

void ShaderManager::setTunnelVision(float tunnelVision) { setFloat("tunnelVision", tunnelVision); }

void ShaderManager::setTime(float time) { setFloat("time", time); }

void ShaderManager::setTexelSize(float texelX, float texelY) { setVec2("uTexelSize", texelX, texelY); }

void ShaderManager::setRxCombined(
    float leftSph, float rightSph,
    float leftCyl, float rightCyl,
    float leftAxis, float rightAxis,
    float leftAdd, float rightAdd
)
{
    setFloat("rxLeftSph", leftSph);
    setFloat("rxRightSph", rightSph);
    setFloat("rxLeftCyl", leftCyl);
    setFloat("rxRightCyl", rightCyl);
    setFloat("rxLeftAxis", leftAxis);
    setFloat("rxRightAxis", rightAxis);
    setFloat("rxLeftAdd", leftAdd);
    setFloat("rxRightAdd", rightAdd);
}

void ShaderManager::setMacularAid(float contrast, float sharpen, float edge, float gamma, float saturation, bool enable)
{
    setFloat("macContrast", contrast);
    setFloat("macSharpen", sharpen);
    setFloat("macEdge", edge);
    setFloat("macGamma", gamma);
    setFloat("macSaturation", saturation);
    setFloat("macEnable", enable ? 1.0f : 0.0f);
}

void ShaderManager::setPrismXY(float prismX, float prismY, float prismScalePx)
{
    setFloat("prismX", prismX);
    setFloat("prismY", prismY);
    setFloat("prismScalePx", prismScalePx);
}

void ShaderManager::setPresbyopiaZones(float nearBottom, float nearTop, float transitionWidth)
{
    setFloat("nearZoneBottom", nearBottom);
    setFloat("nearZoneTop", nearTop);
    setFloat("transitionWidth", transitionWidth);
}

void ShaderManager::setPresbyopiaModel(int model)
{
    setInt("presbyopiaModel", model);
}

void ShaderManager::setRxEnable(bool enableSph, bool enableCyl, bool enableAdd)
{
    setFloat("enableSPH", enableSph ? 1.0f : 0.0f);
    setFloat("enableCYL", enableCyl ? 1.0f : 0.0f);
    setFloat("enableADD", enableAdd ? 1.0f : 0.0f);
}
