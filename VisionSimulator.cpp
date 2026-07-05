// VisionSimulator.cpp

#include "VisionSimulator.h"
#include <iostream>
#include <chrono>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <nlohmann/json.hpp>
using nlohmann::json;
namespace fs = std::filesystem;

// Quad full-screen (UV standard)
static float quadVertices[] = 
{
	// pozitii   // coordonate UV
    -1.0f,  1.0f,  0.0f, 1.0f,
    -1.0f, -1.0f,  0.0f, 0.0f,
     1.0f, -1.0f,  1.0f, 0.0f,

    -1.0f,  1.0f,  0.0f, 1.0f,
     1.0f, -1.0f,  1.0f, 0.0f,
     1.0f,  1.0f,  1.0f, 1.0f
};

VisionSimulator::VisionSimulator() = default;

VisionSimulator::~VisionSimulator() { shutdown(); }

bool VisionSimulator::initialize(int width, int height, const std::string& title) 
{
    windowWidth = width;
    windowHeight = height;
    if (!glfwInit()) 
    {
        std::cerr << "Eroare initializare GLFW\n";
        return false;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    window = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!window) 
    {
        std::cerr << "Eroare creare fereastra GLFW\n";
        glfwTerminate();
        return false;
    }

    glfwMakeContextCurrent(window);
    glfwSetWindowUserPointer(window, this);
    glfwSetFramebufferSizeCallback(window, framebufferSizeCallback);
    glfwSetKeyCallback(window, keyCallback);
    glfwSetDropCallback(window, dropCallback);
    glewExperimental = GL_TRUE;
    GLenum glewError = glewInit();
    if (glewError != GLEW_OK) 
    {
        std::cerr << "Eroare initializare GLEW: " << glewGetErrorString(glewError) << "\n";
        glfwDestroyWindow(window);
        glfwTerminate();
        return false;
    }
    glViewport(0, 0, width, height);
    glClearColor(0.05f, 0.05f, 0.05f, 1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    if (!shaderManager.initialize()) 
    {
        std::cerr << "Eroare la initializarea ShaderManager\n";
        return false;
    }
    if (!createScreenQuad()) 
    {
        std::cerr << "Eroare creare quad\n";
        return false;
    }
    currentTexture = textureLoader.createTestPattern();
    if (currentTexture == 0) 
    {
        std::cerr << "Eroare la crearea texturii de test\n";
        return false;
    }
    createFramebuffer();

    // Pornire server TCP (UI -> C++)
    if (!startTcpServer("127.0.0.1", 5005)) 
        std::cerr << "Atentie: nu pot porni serverul TCP pe 127.0.0.1:5005\n";
    
    // Afisare controale si continut in consola
    printControls();
    printContentInfo();
    return true;
}

bool VisionSimulator::startTcpServer(const std::string& host, int port) 
{
    return tcpServer.start(host, port, [this](const std::string& line) { onTcpLine(line); });
}

void VisionSimulator::stopTcpServer() { tcpServer.stop(); }

bool VisionSimulator::parseEffectString(const std::string& s, ShaderManager::EffectType& out) 
{
    if (s == "PASSTHROUGH") { out = ShaderManager::PASSTHROUGH; return true; }
    if (s == "MYOPIA") { out = ShaderManager::MYOPIA; return true; }
    if (s == "HYPEROPIA") { out = ShaderManager::HYPEROPIA; return true; }
    if (s == "ASTIGMATISM") { out = ShaderManager::ASTIGMATISM; return true; }
    if (s == "PRESBYOPIA") { out = ShaderManager::PRESBYOPIA; return true; }
    if (s == "RX_COMBINED") { out = ShaderManager::RX_COMBINED; return true; }
    if (s == "MACULAR_AID") { out = ShaderManager::MACULAR_AID; return true; }
    if (s == "COLORBLIND_PROTAN") { out = ShaderManager::COLORBLIND_PROTAN; return true; }
    if (s == "COLORBLIND_DEUTAN") { out = ShaderManager::COLORBLIND_DEUTAN; return true; }
    if (s == "COLORBLIND_TRITAN") { out = ShaderManager::COLORBLIND_TRITAN; return true; }
    if (s == "STRABISMUS") { out = ShaderManager::STRABISMUS; return true; }
    if (s == "CATARACT") { out = ShaderManager::CATARACT; return true; }
    if (s == "GLAUCOMA") { out = ShaderManager::GLAUCOMA; return true; }
    return false;
}

void VisionSimulator::onTcpLine(const std::string& line)
{
    // Thread TCP. Nu se atinge OpenGL aici
    try
    {
        json j = json::parse(line);

        // Comenzi
        if (j.contains("cmd") && j["cmd"].is_string())
        {
            const std::string cmd = j["cmd"].get<std::string>();
            PendingCmd pc;

            if (cmd == "loadImage")
            {
                pc.type = PendingCmdType::LOAD_IMAGE;
                pc.s1 = j.value("path", "");
            }
            else if (cmd == "setImageFolder")
            {
                pc.type = PendingCmdType::SET_IMAGE_FOLDER;
                pc.s1 = j.value("path", "");
            }
            else if (cmd == "nextImage")
                pc.type = PendingCmdType::NEXT_IMAGE;
            else if (cmd == "previousImage")
                pc.type = PendingCmdType::PREV_IMAGE;
            else if (cmd == "reload")
            {
                pc.type = PendingCmdType::RELOAD;
                pc.resetParams = j.value("resetParams", false);
            }
            else if (cmd == "setTestPattern")
                pc.type = PendingCmdType::SET_TEST_PATTERN;
            else
                pc.type = PendingCmdType::NONE;

            {
                std::lock_guard<std::mutex> lock(pendingMutex);
                pendingCmd = pc;
                hasPendingCmd = true;
            }
            return;
        }

        // Parametri (effect + rx)
        EyeParameters next = eyeParams;
        ShaderManager::EffectType nextEffect = currentEffect;

        if (j.contains("effect") && j["effect"].is_string())
        {
            ShaderManager::EffectType e;
            if (parseEffectString(j["effect"].get<std::string>(), e))
                nextEffect = e;
        }

        auto read_eye = [&](const char* key, EyeRx& eye)
            {
                if (!j.contains(key) || !j[key].is_object()) return;
                const json& o = j[key];
                if (o.contains("sph"))  eye.sph = o["sph"].get<float>();
                if (o.contains("cyl"))  eye.cyl = o["cyl"].get<float>();
                if (o.contains("axis")) eye.axis = o["axis"].get<float>();
                if (o.contains("add"))  eye.add = o["add"].get<float>();

                if (eye.axis < 0.0f) eye.axis = 0.0f;
                if (eye.axis > 180.0f) eye.axis = 180.0f;
                if (eye.add < 0.0f) eye.add = 0.0f;
            };

        read_eye("left", next.left);
        read_eye("right", next.right);

        if (j.contains("colorBlindType")) next.colorBlindType = j["colorBlindType"].get<int>();
        // Permitem -1 (fara daltonism) sau 0..2 (protan/deutan/tritan)
        if (next.colorBlindType < -1) next.colorBlindType = -1;
        if (next.colorBlindType > 2) next.colorBlindType = 2;
        if (j.contains("colorBlindSeverity")) next.colorBlindSeverity = j["colorBlindSeverity"].get<float>();
        if (j.contains("cataractSeverity")) next.cataractSeverity = j["cataractSeverity"].get<float>();
        if (j.contains("glaucomaSeverity")) next.glaucomaSeverity = j["glaucomaSeverity"].get<float>();
        if (j.contains("tunnelVision")) next.tunnelVision = j["tunnelVision"].get<float>();

        if (j.contains("presbyopiaZones") && j["presbyopiaZones"].is_object()) 
        {
            const json& pz = j["presbyopiaZones"];
            if (pz.contains("nearBottom")) next.nearBottom = pz["nearBottom"].get<float>();
            if (pz.contains("nearTop")) next.nearTop = pz["nearTop"].get<float>();
            if (pz.contains("transitionWidth")) next.transitionWidth = pz["transitionWidth"].get<float>();
        }

                if (j.contains("presbyopiaModel")) next.presbyopiaModel = j["presbyopiaModel"].get<int>();

        // STRABISMUS + PRISM
        if (j.contains("strabismus") && j["strabismus"].is_object())
        {
            const json& s = j["strabismus"];
            if (s.contains("mix")) next.strabMix = s["mix"].get<float>();
            if (s.contains("angle")) next.strabAngle = s["angle"].get<float>();
            if (s.contains("offsetPx")) next.strabOffsetPx = s["offsetPx"].get<float>();

            if (s.contains("prismX")) next.prismX = s["prismX"].get<float>();
            if (s.contains("prismY")) next.prismY = s["prismY"].get<float>();
            if (s.contains("prismScalePx")) next.prismScalePx = s["prismScalePx"].get<float>();
        }

        if (j.contains("macularAid") && j["macularAid"].is_object())
        {
            const json& m = j["macularAid"];
            if (m.contains("contrast")) next.macContrast = m["contrast"].get<float>();
            if (m.contains("sharpen")) next.macSharpen = m["sharpen"].get<float>();
            if (m.contains("edge")) next.macEdge = m["edge"].get<float>();
            if (m.contains("gamma")) next.macGamma = m["gamma"].get<float>();
            if (m.contains("saturation")) next.macSaturation = m["saturation"].get<float>();
            if (m.contains("enable")) next.macEnable = m["enable"].get<bool>();
        }

                // Clamp prezbitism (important ca shader-ul sa nu primeasca valori invalide)
        auto clampf = [](float v, float lo, float hi) { return (std::max)(lo, (std::min)(hi, v)); };
        next.nearBottom = clampf(next.nearBottom, 0.0f, 0.45f);
        next.nearTop = clampf(next.nearTop, 0.55f, 1.0f);
        if (next.nearTop < next.nearBottom + 0.05f) next.nearTop = next.nearBottom + 0.05f;
        next.transitionWidth = clampf(next.transitionWidth, 0.05f, 0.45f);
        next.presbyopiaModel = (next.presbyopiaModel == 1) ? 1 : 0;

auto clamp01 = [](float x) { return (std::max)(0.0f, (std::min)(1.0f, x)); };
        next.colorBlindSeverity = clamp01(next.colorBlindSeverity);
        next.cataractSeverity = clamp01(next.cataractSeverity);
        next.glaucomaSeverity = clamp01(next.glaucomaSeverity);
        next.strabMix = clamp01(next.strabMix);

        if (next.tunnelVision < 0.0f) next.tunnelVision = 0.0f;
        if (next.tunnelVision > 1.0f) next.tunnelVision = 1.0f;

        if (next.prismScalePx < 0.0f) next.prismScalePx = 0.0f;

        {
            std::lock_guard<std::mutex> lock(pendingMutex);
            pendingParams = next;
            pendingEffect = nextEffect;
            hasPending = true;
        }
    }
    catch (...) { /* ignora JSON-urile invalide */ }
}

void VisionSimulator::applyPendingUpdates()
{
    PendingCmd cmdLocal;
    bool doCmd = false;
    EyeParameters paramsLocal{};
    ShaderManager::EffectType effLocal = ShaderManager::PASSTHROUGH;
    bool doParams = false;

    {
        std::lock_guard<std::mutex> lock(pendingMutex);
        if (hasPendingCmd)
        {
            cmdLocal = pendingCmd;
            hasPendingCmd = false;
            doCmd = true;
        }
        if (hasPending)
        {
            paramsLocal = pendingParams;
            effLocal = pendingEffect;
            hasPending = false;
            doParams = true;
        }
    }

    if (doCmd)
    {
        switch (cmdLocal.type)
        {
        case PendingCmdType::LOAD_IMAGE:
            if (!cmdLocal.s1.empty()) loadImage(cmdLocal.s1);
            break;
        case PendingCmdType::SET_IMAGE_FOLDER:
            if (!cmdLocal.s1.empty()) setImageFolder(cmdLocal.s1);
            break;
        case PendingCmdType::NEXT_IMAGE:
            nextImage();
            break;
        case PendingCmdType::PREV_IMAGE:
            previousImage();
            break;
        case PendingCmdType::RELOAD:
            reloadCurrentImage();

            // Reload + resetParams => reset efect + parametri
            if (cmdLocal.resetParams)
            {
                paramsLocal = EyeParameters{};
                effLocal = ShaderManager::PASSTHROUGH;
                doParams = true; // forțează reset chiar dacă exista un payload pending cu valori vechi
            }
            break;

        case PendingCmdType::SET_TEST_PATTERN:
        {
            GLuint newTex = textureLoader.createTestPattern();
            if (newTex != 0)
            {
                if (currentTexture != 0) textureLoader.freeTexture(currentTexture);
                currentTexture = newTex;
                imagePaths.clear();
                currentImageIndex = 0;
                std::cout << "Model de test reincarcat.\n";
                printContentInfo();
            }
            break;
        }
        default: break;
        }
    }

    if (doParams)
    {
        // Semn SPH corect in modul singular (evită “miopie cu SPH pozitiv”)
        if (effLocal == ShaderManager::MYOPIA)
        {
            paramsLocal.left.sph = (std::min)(paramsLocal.left.sph, 0.0f);
            paramsLocal.right.sph = (std::min)(paramsLocal.right.sph, 0.0f);
        }
        else if (effLocal == ShaderManager::HYPEROPIA)
        {
            paramsLocal.left.sph = (std::max)(paramsLocal.left.sph, 0.0f);
            paramsLocal.right.sph = (std::max)(paramsLocal.right.sph, 0.0f);
        }

        eyeParams = paramsLocal;
        currentEffect = effLocal;
    }
}

bool VisionSimulator::createScreenQuad() 
{
    glGenVertexArrays(1, &quadVAO);
    glGenBuffers(1, &quadVBO);
    glBindVertexArray(quadVAO);
    glBindBuffer(GL_ARRAY_BUFFER, quadVBO);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), quadVertices, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(float), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

void VisionSimulator::createFramebuffer()
{
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);

    glGenTextures(1, &textureColorbuffer);
    glBindTexture(GL_TEXTURE_2D, textureColorbuffer);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, windowWidth, windowHeight, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, textureColorbuffer, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        std::cerr << "Framebuffer incomplet! Continuam fara post-processing.\n";
        glDeleteFramebuffers(1, &framebuffer);
        framebuffer = 0;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

bool VisionSimulator::loadImagesFromFolder(const std::string& folderPath)
{
    std::error_code ec;
    if (!fs::exists(folderPath, ec)) 
    {
        std::cout << "Folder inexistent: " << folderPath << "\n";
        return false;
    }
    imagePaths.clear();
    try 
    {
        for (const auto& entry : fs::directory_iterator(folderPath)) 
        {
            if (!entry.is_regular_file()) continue;
            std::string ext = entry.path().extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".bmp" || ext == ".tga" || ext == ".gif") 
                imagePaths.push_back(entry.path().string());
        }
        std::sort(imagePaths.begin(), imagePaths.end());
        if (imagePaths.empty()) 
        {
            std::cout << "Nu s-au gasit imagini in: " << folderPath << "\n";
            return false;
        }
        currentImageIndex = 0;
        return loadImageInternal(imagePaths[currentImageIndex], false);
    }
    catch (...) { return false; }
}

bool VisionSimulator::loadImageInternal(const std::string& imagePath, bool updatePlaylist) 
{
    GLuint newTex = textureLoader.loadImage(imagePath);
    if (newTex == 0) 
    {
        std::cerr << "Eroare loadImage: " << textureLoader.getLastError() << "\n";
        return false;
    }
    if (currentTexture != 0) textureLoader.freeTexture(currentTexture);
    currentTexture = newTex;
    if (updatePlaylist) 
    {
        auto it = std::find(imagePaths.begin(), imagePaths.end(), imagePath);
        if (it != imagePaths.end()) currentImageIndex = (size_t)std::distance(imagePaths.begin(), it);
        else { imagePaths.push_back(imagePath); currentImageIndex = imagePaths.size() - 1; }
    }
    printContentInfo();
    return true;
}

bool VisionSimulator::loadImage(const std::string& imagePath) { return loadImageInternal(imagePath, true); }

void VisionSimulator::nextImage() 
{
    if (imagePaths.empty()) return;
    currentImageIndex = (currentImageIndex + 1) % imagePaths.size();
    loadImageInternal(imagePaths[currentImageIndex], false);
}

void VisionSimulator::previousImage() 
{
    if (imagePaths.empty()) return;
    currentImageIndex = (currentImageIndex + imagePaths.size() - 1) % imagePaths.size();
    loadImageInternal(imagePaths[currentImageIndex], false);
}

void VisionSimulator::reloadCurrentImage() 
{
    if (!imagePaths.empty() && currentImageIndex < imagePaths.size())
    {
        loadImageInternal(imagePaths[currentImageIndex], false);
        return;
    }
    GLuint newTex = textureLoader.createTestPattern();
    if (newTex != 0)
    {
        if (currentTexture != 0) textureLoader.freeTexture(currentTexture);
        currentTexture = newTex;
    }
}

void VisionSimulator::setImageFolder(const std::string& folderPath) 
{
    imageFolder = folderPath;
    loadImagesFromFolder(folderPath);
}

void VisionSimulator::renderFrame() 
{
    GLuint inputTex = currentTexture;
    if (framebuffer != 0) 
    {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
        glViewport(0, 0, windowWidth, windowHeight);
        glClear(GL_COLOR_BUFFER_BIT);
        shaderManager.useEffect(ShaderManager::PASSTHROUGH);
        glBindVertexArray(quadVAO);
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, currentTexture);
        glDrawArrays(GL_TRIANGLES, 0, 6);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, windowWidth, windowHeight);
        inputTex = textureColorbuffer;
    }
    else 
    {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, windowWidth, windowHeight);
    }
    glClear(GL_COLOR_BUFFER_BIT);
    shaderManager.useEffect(currentEffect);
    shaderManager.setTexelSize(1.0f / float(windowWidth), 1.0f / float(windowHeight));
    switch (currentEffect) 
    {
    case ShaderManager::MYOPIA:
    case ShaderManager::HYPEROPIA:
        shaderManager.setDioptrii(eyeParams.left.sph, eyeParams.right.sph);
        break;

    case ShaderManager::ASTIGMATISM:
        shaderManager.setAstigmatismPerEye(
            eyeParams.left.axis, std::abs(eyeParams.left.cyl),
            eyeParams.right.axis, std::abs(eyeParams.right.cyl)
        );
        break;

    case ShaderManager::PRESBYOPIA:
        shaderManager.setAdd(eyeParams.left.add, eyeParams.right.add);
        shaderManager.setPresbyopiaZones(eyeParams.nearBottom, eyeParams.nearTop, eyeParams.transitionWidth);
        shaderManager.setPresbyopiaModel(eyeParams.presbyopiaModel);
        break;
case ShaderManager::RX_COMBINED:
        shaderManager.setRxCombined(
            eyeParams.left.sph, eyeParams.right.sph,
            eyeParams.left.cyl, eyeParams.right.cyl,
            eyeParams.left.axis, eyeParams.right.axis,
            eyeParams.left.add, eyeParams.right.add
        );
        shaderManager.setRxEnable(true, true, true);
        shaderManager.setStrabismus(eyeParams.strabAngle, eyeParams.strabOffsetPx, eyeParams.strabMix);
        shaderManager.setPrismXY(eyeParams.prismX, eyeParams.prismY, eyeParams.prismScalePx);
        shaderManager.setMacularAid(
            eyeParams.macContrast, eyeParams.macSharpen, eyeParams.macEdge,
            eyeParams.macGamma, eyeParams.macSaturation, eyeParams.macEnable
        );
        shaderManager.setPresbyopiaZones(
            eyeParams.nearBottom,
            eyeParams.nearTop,
            eyeParams.transitionWidth
        );
        shaderManager.setPresbyopiaModel(eyeParams.presbyopiaModel);
                // Optiuni suplimentare in RX_COMBINED (aplicate in shader-ul RX_COMBINED)
        shaderManager.setColorBlindType(eyeParams.colorBlindType);
        shaderManager.setColorBlindSeverity(eyeParams.colorBlindSeverity);
        shaderManager.setCataractSeverity(eyeParams.cataractSeverity);
        shaderManager.setGlaucomaSeverity(eyeParams.glaucomaSeverity);
        shaderManager.setTunnelVision(eyeParams.tunnelVision);
        break;

    case ShaderManager::MACULAR_AID:
        shaderManager.setMacularAid(
            eyeParams.macContrast, eyeParams.macSharpen, eyeParams.macEdge,
            eyeParams.macGamma, eyeParams.macSaturation, true
        );
        break;

    case ShaderManager::COLORBLIND_PROTAN:
        shaderManager.setColorBlindType(0);
        shaderManager.setColorBlindSeverity(eyeParams.colorBlindSeverity);
        break;
    case ShaderManager::COLORBLIND_DEUTAN:
        shaderManager.setColorBlindType(1);
        shaderManager.setColorBlindSeverity(eyeParams.colorBlindSeverity);
        break;
    case ShaderManager::COLORBLIND_TRITAN:
        shaderManager.setColorBlindType(2);
        shaderManager.setColorBlindSeverity(eyeParams.colorBlindSeverity);
        break;

    case ShaderManager::STRABISMUS:
        shaderManager.setStrabismus(eyeParams.strabAngle, eyeParams.strabOffsetPx, eyeParams.strabMix);
        shaderManager.setPrismXY(eyeParams.prismX, eyeParams.prismY, eyeParams.prismScalePx);
        break;

    case ShaderManager::CATARACT:
        shaderManager.setCataractSeverity(eyeParams.cataractSeverity);
        break;

    case ShaderManager::GLAUCOMA:
        shaderManager.setGlaucomaSeverity(eyeParams.glaucomaSeverity);
        shaderManager.setTunnelVision(eyeParams.tunnelVision);
        break;

    default: break;
    }
    glBindVertexArray(quadVAO);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, inputTex);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glBindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VisionSimulator::run() 
{
    auto lastTime = std::chrono::high_resolution_clock::now();
    while (window && !glfwWindowShouldClose(window)) 
    {
        auto now = std::chrono::high_resolution_clock::now();
        float elapsed = std::chrono::duration<float>(now - lastTime).count();
        lastTime = now;
        currentTime += elapsed;
        applyPendingUpdates();
        renderFrame();
        glfwSwapBuffers(window);
        glfwPollEvents();
    }
}

void VisionSimulator::shutdown() 
{
    stopTcpServer();
    textureLoader.cleanup();
    if (quadVAO) glDeleteVertexArrays(1, &quadVAO);
    if (quadVBO) glDeleteBuffers(1, &quadVBO);
    if (framebuffer) glDeleteFramebuffers(1, &framebuffer);
    if (textureColorbuffer) glDeleteTextures(1, &textureColorbuffer);
    quadVAO = quadVBO = framebuffer = textureColorbuffer = 0;
    if (currentTexture) 
    {
        textureLoader.freeTexture(currentTexture);
        currentTexture = 0;
    }
    if (window) 
    {
        glfwDestroyWindow(window);
        window = nullptr;
    }
    glfwTerminate();
}

void VisionSimulator::framebufferSizeCallback(GLFWwindow* window, int width, int height)
{
    auto* sim = static_cast<VisionSimulator*>(glfwGetWindowUserPointer(window));
    if (!sim) return;
    sim->windowWidth = width;
    sim->windowHeight = height;
    glViewport(0, 0, width, height);
    if (sim->textureColorbuffer != 0)
    {
        glBindTexture(GL_TEXTURE_2D, sim->textureColorbuffer);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB, width, height, 0, GL_RGB, GL_UNSIGNED_BYTE, nullptr);

        // Re-aplica wrap dupa resize
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

        glBindTexture(GL_TEXTURE_2D, 0);
    }
}

void VisionSimulator::keyCallback(GLFWwindow* window, int key, int, int action, int) {
    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS) 
        glfwSetWindowShouldClose(window, true);
}

void VisionSimulator::dropCallback(GLFWwindow* window, int count, const char** paths) 
{
    auto* sim = static_cast<VisionSimulator*>(glfwGetWindowUserPointer(window));
    if (!sim || count <= 0) return;
    sim->loadImage(paths[0]);
}

void VisionSimulator::printControls() const 
{
    std::cout << "============================\n";
    std::cout << "Vision Simulator\n";
    std::cout << "TCP: 127.0.0.1:5005 (JSON + newline)\n";
    std::cout << "Control principal: UI Python\n";
    std::cout << "ESC: inchidere\n";
    std::cout << "============================\n\n";
}

void VisionSimulator::printContentInfo() const 
{
    std::cout << "=== CONTINUT CURENT ===\n";
    if (!imagePaths.empty()) 
        std::cout << "Imagine: " << imagePaths[currentImageIndex] << "\n";
    else std::cout << "Test pattern\n";
    std::cout << "======================\n\n";
}