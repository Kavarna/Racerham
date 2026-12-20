#include "Game.h"
#include "Application.h"

#include "Check.h"
#include "Exceptions.h"
#include "FileHelpers.h"
#include "GLFW/glfw3.h"
#include "Gameplay/Components/Mesh.h"
#include "Gameplay/Components/Renderable.h"
#include "Gameplay/Components/RigidBody.h"
#include "Gameplay/Components/Update.h"
#include "Gameplay/Managers/MaterialManager.h"
#include "Gameplay/PhysicsDebugDraw.h"
#include "Gameplay/Systems/BasicRendering.h"
#include "Gameplay/Systems/Physics.h"
#include "Renderer/Vulkan/Buffer.h"
#include "Renderer/Vulkan/CommandList.h"
#include "Renderer/Vulkan/Image.h"
#include "Renderer/Vulkan/MemoryAllocator.h"
#include "Renderer/Vulkan/Renderer.h"
#include "Utils/Constants.h"
#include "Utils/Vertex.h"

#include "Components/Base.h"

#include "glm/ext/matrix_transform.hpp"
#include "glm/ext/quaternion_common.hpp"
#include "glm/fwd.hpp"
#include "glm/glm.hpp"
#include "stb_image/stb_image.h"
#include "vulkan/vulkan_core.h"
#include <array>
#include <cmath>
#include <string_view>

Game::Game(Vulkan::CommandList &initCommandList)
{
    InitScene(initCommandList);
    InitSystems(initCommandList);

    OnResize();

    if (mState.isDeveloper)
    {
        mPhysicsDebug = PhysicsDebugDraw(&mBatchRenderer);
        mPhysicsSystem.SetDebugInterface(&mPhysicsDebug);
    }
}

Game::~Game()
{
    mEntities.clear();
}

void Game::InitScene(Vulkan::CommandList &initCommandList)
{
    AddTestEntity("TestEntity1", initCommandList);
    AddGround(initCommandList);
    BakeRenderingBuffers(initCommandList);
}

void Game::InitSystems(Vulkan::CommandList &initCommandList)
{
    mBasicRenderSystem.SetDirectionalLight(initCommandList, glm::vec3(1.0f, 1.0f, 0.0f), glm::vec4(1.0f),
                                           glm::vec4(0.2f));
}

void Game::BakeRenderingBuffers(Vulkan::CommandList &initCommandList)
{
    /* Create staged buffers and copy data into them */
    Vulkan::Buffer stagingVertexBuffer =
        Vulkan::Buffer(sizeof(decltype(mStagedVertexBuffer)::value_type), mStagedVertexBuffer.size(),
                       VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingVertexBuffer.Copy(mStagedVertexBuffer.data());

    Vulkan::Buffer stagingIndexBuffer = Vulkan::Buffer(
        sizeof(u32), mStagedIndexBuffer.size(), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    stagingIndexBuffer.Copy(mStagedIndexBuffer.data());

    /* Create vertex & index buffer */
    mGlobalVertexBuffer = Vulkan::Buffer(sizeof(decltype(mStagedVertexBuffer)::value_type), mStagedVertexBuffer.size(),
                                         VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    mGlobalIndexBuffer = Vulkan::Buffer(sizeof(u32), mStagedIndexBuffer.size(),
                                        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT);

    /* Perfom copy from staged buffer to actual buffers */
    initCommandList.CopyBuffer(mGlobalVertexBuffer, stagingVertexBuffer);
    initCommandList.CopyBuffer(mGlobalIndexBuffer, stagingIndexBuffer);

    /* Save temporary buffers in order to safely delete them later */
    initCommandList.AddLocalBuffer(std::move(stagingVertexBuffer));
    initCommandList.AddLocalBuffer(std::move(stagingIndexBuffer));

    mBasicRenderSystem.SetRenderingBuffers(&mGlobalVertexBuffer, &mGlobalIndexBuffer);
}

void Game::InitSizeDependentResources()
{
    glm::vec2 windowDimensions = Application::Get()->GetWindowDimensions();
    /* Create simple camera */
    mCamera =
        Camera(glm::vec3(0.0f, 3.0f, -5.0f), (f32)windowDimensions.x, (f32)windowDimensions.y, glm::pi<float>() / 4);

    Vulkan::Image::Info2D depthInfo;
    {
        depthInfo.width = (u32)windowDimensions.x;
        depthInfo.height = (u32)windowDimensions.y;
        depthInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        depthInfo.format = Vulkan::Renderer::Get()->GetDefaultDepthFormat();
        depthInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    mDepthImage = Vulkan::Image(depthInfo);
}

void Game::OnResize()
{
    mBasicRenderSystem.OnResize();
    mBatchRenderer.OnResize();

    InitSizeDependentResources();
}

Components::Mesh Game::InitGeometry(std::string_view path)
{
    if (path == "quad")
    {
        static bool initialized = false;
        static Components::Mesh mesh = {};
        if (initialized)
        {
            return mesh;
        }

        u32 firstVertex = (u32)mStagedVertexBuffer.size();
        u32 firstIndex = (u32)mStagedIndexBuffer.size();

        mStagedVertexBuffer.reserve(mStagedVertexBuffer.size() + 4);
        mStagedIndexBuffer.reserve(mStagedIndexBuffer.size() + 6);

        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f);
        mStagedIndexBuffer.emplace_back(0);
        mStagedIndexBuffer.emplace_back(1);
        mStagedIndexBuffer.emplace_back(2);
        mStagedIndexBuffer.emplace_back(0);
        mStagedIndexBuffer.emplace_back(2);
        mStagedIndexBuffer.emplace_back(3);

        mesh.path = path;
        mesh.indices.firstIndex = firstIndex;
        mesh.indices.firstVertex = firstVertex;
        mesh.indices.indexCount = 6;
        mesh.indices.vertexCount = 3;

        initialized = true;
        return mesh;
    }
    else if (path == "cube")
    {
        static bool initialized = false;
        static Components::Mesh mesh = {};
        if (initialized)
        {
            return mesh;
        }

        u32 firstVertex = (u32)mStagedVertexBuffer.size();
        u32 firstIndex = (u32)mStagedIndexBuffer.size();
        constexpr u32 vertexCount = 24;
        constexpr u32 indexCount = 36;

        mStagedVertexBuffer.reserve(mStagedVertexBuffer.size() + vertexCount);
        mStagedIndexBuffer.reserve(mStagedIndexBuffer.size() + indexCount);

        // Define cube vertices (position + normal)
        // -Z (Back)
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f);

        // +Z (Front)
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 1.0f);

        // -Y (Bottom)
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 1.0f);

        // +Y (Top)
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f);

        // -X (Left)
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, -1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, 1.0f, 1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(-1.0f, -1.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f, 1.0f);

        // +X (Right)
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, -1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
        mStagedVertexBuffer.emplace_back(1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f);
        mStagedVertexBuffer.emplace_back(1.0f, -1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);

        u32 indices[] = {
            0,  1,  2,  0,  2,  3,  // back
            4,  5,  6,  4,  6,  7,  // front
            8,  9,  10, 8,  10, 11, // bottom
            12, 13, 14, 12, 14, 15, // top
            16, 17, 18, 16, 18, 19, // left
            20, 21, 22, 20, 22, 23  // right
        };
        mStagedIndexBuffer.insert(mStagedIndexBuffer.end(), std::begin(indices), std::end(indices));

        mesh.path = path;
        mesh.indices.firstIndex = firstIndex;
        mesh.indices.firstVertex = firstVertex;
        mesh.indices.indexCount = indexCount;
        mesh.indices.vertexCount = vertexCount;

        initialized = true;
        return mesh;
    }

    /* Very javaeque of me */
    throw Jnrlib::Exceptions::JNRException(Format("Could not find mesh for path ", path));
    return {};
}

Entity *Game::AddTestEntity(std::string_view name, Vulkan::CommandList &initCommandList)
{
    auto materialManager = Managers::MaterialManager::Get();
    auto image = materialManager->LoadImage("signature.jpg", initCommandList);
    Managers::MaterialManager::Material whiteMaterial;
    {
        whiteMaterial.color = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
        whiteMaterial.textureIndex = image;
    }
    u32 materialIndex = materialManager->AddMaterial("white", std::move(whiteMaterial));

    Entity *entity = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);

    glm::mat4x4 world = glm::identity<glm::mat4x4>();
    world = glm::translate(world, glm::vec3(0.0f, 50.0f, 0.0f));
    entity->AddComponent(Components::Base{
        .world = world, .name = std::string(name), .inverseWorld = glm::inverse(world), .entityPtr = entity});
    entity->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(entity);
    entity->UpdateBase();

    entity->AddComponent(InitGeometry("cube"));
    entity->AddComponent(mPhysicsSystem.CreateRigidBody(entity->GetComponent<Components::Base>(),
                                                        entity->GetComponent<Components::Mesh>(), 1.0f));
    entity->AddComponent(Components::Renderable{.materialIndex = materialIndex});

    mEntities.push_back(entity);

    return mEntities.back();
}

Entity *Game::AddGround(Vulkan::CommandList &initCommandList)
{
    auto materialManager = Managers::MaterialManager::Get();
    auto image = materialManager->LoadImage("signature2.jpg", initCommandList);
    Managers::MaterialManager::Material greenMaterial;
    {
        greenMaterial.color = glm::vec4(0.0f, 1.0f, 0.0f, 1.0f);
        greenMaterial.textureIndex = image;
    }
    u32 materialIndex = materialManager->AddMaterial("green", std::move(greenMaterial));

    Entity *entity = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);

    glm::mat4x4 world = glm::identity<glm::mat4x4>();
    world = glm::translate(world, glm::vec3(-96.0f, 0.0f, -96.0f));
    entity->AddComponent(Components::Base{
        .world = world, .name = std::string("Ground"), .inverseWorld = glm::inverse(world), .entityPtr = entity});
    entity->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(entity);
    entity->UpdateBase();

    entity->AddComponent(InitTerrainGeometry());
    static auto terrain = LoadTerrainHeightmap();
    entity->AddComponent(mPhysicsSystem.CreateHeightfieldRigidBody(
        entity->GetComponent<Components::Base>(), (int)terrain.width, (int)terrain.height, terrain.samples.data(),
        terrain.minHeight, terrain.maxHeight, 3.0f, 3.0f));
    entity->AddComponent(Components::Renderable{.materialIndex = materialIndex});

    mEntities.push_back(entity);

    // The first tile's image-authored flat edge is on -Z. Place the second
    // tile beyond it, rotated so its own flat edge faces back across the gap.
    Entity *second = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);
    glm::mat4x4 secondWorld = glm::identity<glm::mat4x4>();
    secondWorld = glm::translate(secondWorld, glm::vec3(96.0f, 0.0f, -102.0f));
    secondWorld = glm::rotate(secondWorld, glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    second->AddComponent(Components::Base{.world = secondWorld, .name = std::string("GroundRotated"),
                                          .inverseWorld = glm::inverse(secondWorld), .entityPtr = second});
    second->AddComponent(Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES,
                                            .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(second);
    second->UpdateBase();
    second->AddComponent(InitTerrainGeometry());
    second->AddComponent(mPhysicsSystem.CreateHeightfieldRigidBody(
        second->GetComponent<Components::Base>(), (int)terrain.width, (int)terrain.height, terrain.samples.data(),
        terrain.minHeight, terrain.maxHeight, 3.0f, 3.0f, true));
    second->AddComponent(Components::Renderable{.materialIndex = materialIndex});
    mEntities.push_back(second);

    return mEntities.back();
}

Components::Mesh Game::InitTerrainGeometry()
{
    auto terrain = LoadTerrainHeightmap();
    constexpr float terrainSpacing = 3.0f;
    constexpr float terrainHeightScale = 3.0f;
    u32 width = terrain.width;
    u32 height = terrain.height;
    Components::Mesh mesh{};
    mesh.path = "terrain";
    mesh.indices.firstVertex = (u32)mStagedVertexBuffer.size();
    mesh.indices.firstIndex = (u32)mStagedIndexBuffer.size();
    mesh.indices.vertexCount = width * height;
    mesh.indices.indexCount = (width - 1) * (height - 1) * 6;
    mStagedVertexBuffer.reserve(mStagedVertexBuffer.size() + mesh.indices.vertexCount);
    mStagedIndexBuffer.reserve(mStagedIndexBuffer.size() + mesh.indices.indexCount);
    for (u32 z = 0; z < height; ++z)
    {
        for (u32 x = 0; x < width; ++x)
        {
            auto sample = [&](int sx, int sz) {
                sx = glm::clamp(sx, 0, (int)width - 1);
                sz = glm::clamp(sz, 0, (int)height - 1);
                return terrain.samples[sz * width + sx] * terrainHeightScale;
            };
            float h = terrain.samples[z * width + x] * terrainHeightScale;
            glm::vec3 normal = glm::normalize(glm::vec3(sample((int)x - 1, (int)z) - sample((int)x + 1, (int)z), 2.0f,
                                                        sample((int)x, (int)z - 1) - sample((int)x, (int)z + 1)));
            mStagedVertexBuffer.emplace_back((float)x * terrainSpacing, h, (float)z * terrainSpacing, normal.x,
                                             normal.y, normal.z, (float)x / 8.0f, (float)z / 8.0f);
        }
    }
    for (u32 z = 0; z < height - 1; ++z)
    {
        for (u32 x = 0; x < width - 1; ++x)
        {
            u32 a = z * width + x;
            u32 b = a + 1;
            u32 c = a + width;
            u32 d = c + 1;
            mStagedIndexBuffer.insert(mStagedIndexBuffer.end(), {a, b, c, b, d, c});
        }
    }
    return mesh;
}

Game::TerrainData Game::LoadTerrainHeightmap()
{
    int width = 0, height = 0, channels = 0;
    auto path = Jnrlib::ResolvePath("terrain_heightmap.png").string();
    stbi_uc *pixels = stbi_load(path.c_str(), &width, &height, &channels, 1);
    ThrowIfFailed(pixels != nullptr, "Unable to load terrain heightmap ", path);
    TerrainData terrain{(u32)width, (u32)height, 0.0f, 12.0f, {}};
    terrain.samples.resize((size_t)width * (size_t)height);
    for (size_t i = 0; i < terrain.samples.size(); ++i)
        terrain.samples[i] = (pixels[i] / 255.0f) * (terrain.maxHeight - terrain.minHeight);
    stbi_image_free(pixels);
    return terrain;
}

void Game::Update(float dt)
{
    auto &perFrameResources = mPerFrameResources[mCurrentFrame];
    auto *application = Application::Get();

    static float totalTime = 0.0f;
    totalTime += dt;
    if (totalTime >= 1.0f)
    {
        totalTime -= 1.0f;
    }

    float cameraSpeed = 5.0f;
    if (application->IsKeyPressed(GLFW_KEY_LEFT_SHIFT))
    {
        cameraSpeed *= 30;
    }
    if (application->IsKeyPressed(GLFW_KEY_W) || application->IsKeyPressed(GLFW_KEY_UP))
    {
        mCamera.MoveForward(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_S) || application->IsKeyPressed(GLFW_KEY_DOWN))
    {
        mCamera.MoveBackward(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_A) || application->IsKeyPressed(GLFW_KEY_LEFT))
    {
        mCamera.StrafeLeft(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_D) || application->IsKeyPressed(GLFW_KEY_RIGHT))
    {
        mCamera.StrafeRight(dt * cameraSpeed);
    }

    static bool spaceWasPressed = false;
    bool spaceIsPressed = application->IsKeyPressed(GLFW_KEY_SPACE);
    if (spaceIsPressed && !spaceWasPressed)
    {
        auto &rigidBody = mEntities[0]->GetComponent<Components::RigidBody>();
        rigidBody.rigidBody->activate(true);
        rigidBody.rigidBody->applyCentralImpulse(btVector3(0.0f, 5.0f, 0.0f));
        btVector3 spin(0, 5, 5); // Spin around the Y-axis
        rigidBody.rigidBody->setAngularVelocity(spin);
    }
    spaceWasPressed = spaceIsPressed;

    auto mouseMovement = application->GetMouseRelativePosition();
    mCamera.Pitch(mouseMovement.y);
    mCamera.Yaw(mouseMovement.x);

    /* Update the camera */
    if (mCamera.Update())
    {
        mBasicRenderSystem.UpdateCamera(mCamera);
    }

    mPhysicsSystem.Update(dt, mRegistry);
}

void Game::Render()
{
    auto &cmdList = mPerFrameResources[mCurrentFrame].commandList;
    auto &isCmdListDone = mPerFrameResources[mCurrentFrame].isCommandListDone;

    isCmdListDone.Wait();
    isCmdListDone.Reset();

    cmdList.Begin();
    {
        f32 backgroundColor[4] = {0.2f, 0.2f, 0.2f, 1.0f};
        cmdList.BeginRenderingOnBackbuffer(backgroundColor, &mDepthImage, false);
        mBasicRenderSystem.Render(cmdList, mCurrentFrame, mRegistry, mEntities.size());
        mBatchRenderer.Render(cmdList, mCamera);
        cmdList.EndRendering();
    }
    cmdList.End();

    cmdList.SubmitToScreen(isCmdListDone);

    /* Finish the frame and update the dirty flag */
    mCurrentFrame = (mCurrentFrame + 1) % Constants::MAX_IN_FLIGHT_FRAMES;
    mUpdateFrameSystem.Update(mRegistry);
}
