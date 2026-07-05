// VisionSimulator.h
#ifndef VISIONSIMULATOR_H
#define VISIONSIMULATOR_H

#include "ShaderManager.h"
#include "TextureLoader.h"
#include "TcpJsonServer.h"
#include <GL/glew.h>
#include <GLFW/glfw3.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>

class VisionSimulator 
{
public:
    VisionSimulator();
    ~VisionSimulator();

    bool initialize(int width = 1024, int height = 768, const std::string& title = "Vision Simulator");
    void run();
    void shutdown();

    bool startTcpServer(const std::string& host, int port);
    void stopTcpServer();

private:
    GLFWwindow* window = nullptr;
    int windowWidth = 1024;
    int windowHeight = 768;

    GLuint quadVAO = 0;
    GLuint quadVBO = 0;

    GLuint framebuffer = 0;
    GLuint textureColorbuffer = 0;

    GLuint currentTexture = 0;

    ShaderManager shaderManager;
    TextureLoader textureLoader;
    TcpJsonServer tcpServer;

    // Slideshow imagini
    std::vector<std::string> imagePaths;
    size_t currentImageIndex = 0;
    std::string imageFolder;

    // Parametrii pentru efecte
    struct EyeRx 
    {
		float sph = 0.0f;     // Dioptrii sferice (miopie, hipermetropie)
		float cyl = 0.0f;     // Dioptrii cilindrice (astigmatism)
		float axis = 0.0f;    // Unghi astigmatism (0..180)
		float add = 0.0f;     // Dioptrii aditionale (prezbitism)
    };

    struct EyeParameters 
    {
        EyeRx left;
        EyeRx right;

		// Daltonism
        int colorBlindType = 0;
        float colorBlindSeverity = 1.0f;

		// Cataracta + Glaucom
        float cataractSeverity = 0.0f;
        float glaucomaSeverity = 0.0f;
        float tunnelVision = 0.7f;

		// Strabism (prism)
        float strabAngle = 10.0f;
        float strabOffsetPx = 12.0f;
        float strabMix = 0.5f;
        float prismX = 0.0f;
        float prismY = 0.0f;
        float prismScalePx = 0.0f;

        // Prezbitism
        float nearTop = 0.65f;
        float nearBottom = 0.15f;
        float transitionWidth = 0.20f;
        int presbyopiaModel = 0; // 0=curba(pow), 1=latime(width)

		// Degenerare maculara
        float macContrast = 1.2f;
        float macSharpen = 1.0f;
        float macEdge = 1.0f;
        float macGamma = 1.0f;
        float macSaturation = 1.0f;
        bool macEnable = true;
    };

    EyeParameters eyeParams;
    ShaderManager::EffectType currentEffect = ShaderManager::PASSTHROUGH;
    float currentTime = 0.0f;

	// Pentru comunicarea intre thread-ul TCP (care primeste comenzi/parametri)
    // si thread-ul principal (care face randarea)
    enum class PendingCmdType 
    {
        NONE,
        LOAD_IMAGE,
        SET_IMAGE_FOLDER,
        NEXT_IMAGE,
        PREV_IMAGE,
        RELOAD,
        SET_TEST_PATTERN
    }; 
    struct PendingCmd 
    {
        PendingCmdType type = PendingCmdType::NONE;
		std::string s1; // cale fisier sau folder, dupa caz
        bool resetParams = false;
    };
    std::mutex pendingMutex;
    bool hasPending = false;
    EyeParameters pendingParams;
    ShaderManager::EffectType pendingEffect = ShaderManager::PASSTHROUGH;
    bool hasPendingCmd = false;
    PendingCmd pendingCmd;

    // TCP
    void onTcpLine(const std::string& line);
    void applyPendingUpdates();
    bool parseEffectString(const std::string& s, ShaderManager::EffectType& out);

    // OpenGL
    bool createScreenQuad();
    void createFramebuffer();
    void renderFrame();

    // Continut
    bool loadImagesFromFolder(const std::string& folderPath);
    bool loadImageInternal(const std::string& imagePath, bool updatePlaylist);
    bool loadImage(const std::string& imagePath);
    void nextImage();
    void previousImage();
    void reloadCurrentImage();
    void setImageFolder(const std::string& folderPath);

    // Debug
    void printControls() const;
    void printContentInfo() const;

    // GLFW callbacks
    static void framebufferSizeCallback(GLFWwindow* window, int width, int height);
    static void keyCallback(GLFWwindow* window, int key, int scancode, int action, int mods);
    static void dropCallback(GLFWwindow* window, int count, const char** paths);

	// Se interzice copierea/mutarea pentru a evita 
    // probleme cu resursele OpenGL si thread-ul TCP
    VisionSimulator(const VisionSimulator&) = delete;
    VisionSimulator& operator=(const VisionSimulator&) = delete;
};

#endif