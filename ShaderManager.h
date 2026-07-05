// ShaderManager.h
#ifndef SHADERMANAGER_H
#define SHADERMANAGER_H

#include <GL/glew.h>
#include <string>
#include <unordered_map>

#ifdef PASSTHROUGH
#undef PASSTHROUGH // evita conflictul cu ShaderManager::PASSTHROUGH
#endif

class ShaderManager 
{
public:
	// Tipuri de efecte vizuale
    enum EffectType 
    {
		PASSTHROUGH,        // vedere normala, fara efecte
		MYOPIA,             // miopie (SPH negativ)
		HYPEROPIA,          // hipermetropie (SPH pozitiv)
		ASTIGMATISM,        // astigmatism (CYL + AXIS)
		PRESBYOPIA,         // prezbitism (ADD)
		RX_COMBINED,        // reteta completa SPH/CYL/AXIS/ADD
        MACULAR_AID,        // ajutor pentru claritate (degenerare maculara)
		COLORBLIND_PROTAN,  // daltonism - protanopie
		COLORBLIND_DEUTAN,  // daltonism - deuteranopie
		COLORBLIND_TRITAN,  // daltonism - tritanopie
		STRABISMUS,         // strabism (prism)
		CATARACT,           // cataracta
		GLAUCOMA            // glaucom
    };

	// Constructor/destructor si initializare
    ShaderManager();
    ~ShaderManager();
    bool initialize();

	// Activare shader pentru un anumit efect
    void useEffect(EffectType type);
    GLuint getCurrentProgram() const { return currentProgram; }

	// Setare uniforme pentru shader-ul curent (daca exista)
    void setFloat(const std::string& name, float value);
    void setInt(const std::string& name, int value);
    void setVec2(const std::string& name, float x, float y);
    void setVec3(const std::string& name, float x, float y, float z);
    void setBool(const std::string& name, bool value);

    // SPH per ochi (folosit la MYOPIA/HYPEROPIA)
    void setDioptrii(float leftSph, float rightSph);

    // ASTIGMATISM global (compatibilitate)
    void setAstigmatism(float axisDeg, float cylAbs);

    // ASTIGMATISM per ochi (CYL + AXIS)
    void setAstigmatismPerEye(float leftAxisDeg, float leftCylAbs,
        float rightAxisDeg, float rightCylAbs);

    // Prezbitism(ADD)
    void setAdd(float leftAdd, float rightAdd);
    void setPresbyopiaZones(float nearBottom, float nearTop, float transitionWidth);
    void setPresbyopiaModel(int model);
    void setRxEnable(bool enableSph, bool enableCyl, bool enableAdd);

	// Daltonism
    void setColorBlindType(int type);
    void setColorBlindSeverity(float severity);

	// Cataracta + Glaucom
    void setCataractSeverity(float severity);
    void setGlaucomaSeverity(float severity);
    void setTunnelVision(float tunnelVision);
    
    // Set pentru RX_COMBINED
    void setRxCombined(
        float leftSph, float rightSph,
        float leftCyl, float rightCyl,
        float leftAxis, float rightAxis,
        float leftAdd, float rightAdd
    );

	// Timp pentru animatii (ex: cataracta)
    void setTime(float time);

    // Setare parametrii degenerare macculara
    void setMacularAid(float contrast, float sharpen, float edge, float gamma, float saturation, bool enable);

    // Sampling corect, rezolutie-independent
    void setTexelSize(float texelX, float texelY);

    // Strabism (PRISM)
    // prismDelta: prism diopters (Δ)
    // baseDeg: directia bazei (0..360), similar cu unghiul
    // mix: cat de mult se amesteca imaginea deplasata
    // prismScalePx: conversie Δ -> pixeli (tuning vizual)
    void setPrism(float prismDelta, float baseDeg, float mix);
    void setPrismScalePx(float prismScalePx);
    void setPrismXY(float prismX, float prismY, float prismScalePx);

	// Strabism (compatibilitate veche, angle/offset/mix)
	void setStrabismus(float angleDeg, float offsetPx, float mixFactor);

private:
    std::unordered_map<EffectType, GLuint> shaderPrograms;
    GLuint currentProgram;

	// Functii de creare a shader-elor pentru fiecare efect
    bool createPassthroughShader();
    bool createMyopiaShader();
	bool createPresbyopiaShader();
    bool createHyperopiaShader();
    bool createAstigmatismShader();
	bool createRxCombinedShader();
	bool createMacularAidShader();
    bool createColorBlindShader();
    bool createStrabismusPrismShader();
    bool createCataractShader();
    bool createGlaucomaShader();

	// Functii auxiliare pentru compilare si linkare
    bool compileAndLinkShader(EffectType type, const char* vertexSource, const char* fragmentSource);
    GLuint compileShader(GLenum type, const char* source);

	// Sursa comuna pentru vertex shader (poate fi aceeasi pentru 
    // toate efectele, daca nu avem nevoie de atribute specifice)
    static const char* commonVertexSource();
};

#endif