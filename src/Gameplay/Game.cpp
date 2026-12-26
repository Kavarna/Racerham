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
#include "Gameplay/Managers/GeometryManager.h"
#include "Gameplay/Managers/MaterialManager.h"
#include "Gameplay/PhysicsDebugDraw.h"
#include "Gameplay/Systems/AccelerateRendering.h"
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
    Systems::AccelerateRendering::AccelerationStructures::Destroy();
    mEntities.clear();
}

void Game::InitScene(Vulkan::CommandList &initCommandList)
{
    auto *geometryManager = Managers::GeometryManager::Get();
    AddTestEntity("TestEntity1", initCommandList);
    AddGround(initCommandList);
    AddControllableCube();
    geometryManager->Flush(initCommandList);
    mBasicRenderSystem.SetRenderingBuffers(&geometryManager->GetVertexBuffer(), &geometryManager->GetIndexBuffer());
    mHybridRenderSystem.SetRenderingBuffers(&geometryManager->GetVertexBuffer(), &geometryManager->GetIndexBuffer());
}

void Game::InitSystems(Vulkan::CommandList &initCommandList)
{
    mBasicRenderSystem.SetDirectionalLight(initCommandList, glm::vec3(1.0f, 1.0f, 0.0f), glm::vec4(1.0f),
                                           glm::vec4(0.2f));
    mHybridRenderSystem.SetDirectionalLight(initCommandList, glm::vec3(1.0f, 1.0f, 0.0f), glm::vec4(1.0f),
                                            glm::vec4(0.2f));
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
        depthInfo.samples = Vulkan::Renderer::Get()->GetMsaaSamples();
    }
    mDepthImage = Vulkan::Image(depthInfo);

    Vulkan::Image::Info2D colorInfo{};
    colorInfo.width = (u32)windowDimensions.x;
    colorInfo.height = (u32)windowDimensions.y;
    colorInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    colorInfo.format = Vulkan::Renderer::Get()->GetBackbufferFormat();
    colorInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    colorInfo.samples = Vulkan::Renderer::Get()->GetMsaaSamples();
    mMsaaColorImage = Vulkan::Image(colorInfo);
}

void Game::OnResize()
{
    mBasicRenderSystem.OnResize();
    mHybridRenderSystem.OnResize();
    mBatchRenderer.OnResize();

    InitSizeDependentResources();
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

    auto geometryManager = Managers::GeometryManager::Get();
    Entity *entity = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);

    glm::mat4x4 world = glm::identity<glm::mat4x4>();
    world = glm::translate(world, glm::vec3(0.0f, 21.0f, -99.0f));
    entity->AddComponent(Components::Base{
        .world = world, .name = std::string(name), .inverseWorld = glm::inverse(world), .entityPtr = entity});
    entity->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(entity);
    entity->UpdateBase();

    entity->AddComponent(geometryManager->InitCube());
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
    Managers::MaterialManager::Material bridgeMaterial;
    bridgeMaterial.color = glm::vec4(0.42f, 0.19f, 0.07f, 1.0f);
    u32 bridgeMaterialIndex = materialManager->AddMaterial("bridge_wood", std::move(bridgeMaterial));
    Managers::MaterialManager::Material waterMaterial;
    waterMaterial.color = glm::vec4(0.0f, 0.25f, 0.9f, 1.0f);
    u32 waterMaterialIndex = materialManager->AddMaterial("water", std::move(waterMaterial));

    auto geometryManager = Managers::GeometryManager::Get();
    Entity *entity = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);

    glm::mat4x4 world = glm::identity<glm::mat4x4>();
    world = glm::translate(world, glm::vec3(-96.0f, 0.0f, -96.0f));
    entity->AddComponent(Components::Base{
        .world = world, .name = std::string("Ground"), .inverseWorld = glm::inverse(world), .entityPtr = entity});
    entity->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(entity);
    entity->UpdateBase();

    auto terrainMeshComponent = geometryManager->Init("terrain", "terrain_heightmap.png");
    auto terrainData = reinterpret_cast<Managers::GeometryManager::TerrainData *>(
        geometryManager->GetMeshAdditionalData("terrain", "terrain_heightmap.png"));
    entity->AddComponent(terrainMeshComponent);
    entity->AddComponent(mPhysicsSystem.CreateHeightfieldRigidBody(
        entity->GetComponent<Components::Base>(), (int)terrainData->width, (int)terrainData->height,
        terrainData->samples.data(), terrainData->minHeight, terrainData->maxHeight, 3.0f, 3.0f));
    entity->AddComponent(Components::Renderable{.materialIndex = materialIndex});

    mEntities.push_back(entity);

    // Add the matching terrain tile rotated so its flat edge faces the first tile.
    Entity *second = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);
    glm::mat4x4 secondWorld = glm::identity<glm::mat4x4>();
    secondWorld = glm::translate(secondWorld, glm::vec3(96.0f, 0.0f, -102.0f));
    secondWorld = glm::rotate(secondWorld, glm::pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    second->AddComponent(Components::Base{.world = secondWorld,
                                          .name = std::string("GroundRotated"),
                                          .inverseWorld = glm::inverse(secondWorld),
                                          .entityPtr = second});
    second->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(second);
    second->UpdateBase();
    second->AddComponent(geometryManager->Init("terrain", "terrain_heightmap.png"));
    second->AddComponent(mPhysicsSystem.CreateHeightfieldRigidBody(
        second->GetComponent<Components::Base>(), (int)terrainData->width, (int)terrainData->height,
        terrainData->samples.data(), terrainData->minHeight, terrainData->maxHeight, 3.0f, 3.0f, true));
    second->AddComponent(Components::Renderable{.materialIndex = materialIndex});
    mEntities.push_back(second);

    constexpr u32 plankCount = 10;
    constexpr float flatEdgeHeight = (128.0f / 255.0f) * 12.0f * 3.0f;
    constexpr float plankLength = 0.6f;
    constexpr float plankHalfLength = plankLength * 0.5f;
    std::array<Components::RigidBody, plankCount> plankBodies{};
    for (u32 i = 0; i < plankCount; ++i)
    {
        Entity *plank = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);
        float z = -96.0f - (i + 0.5f) * plankLength;
        glm::mat4x4 plankWorld = glm::identity<glm::mat4x4>();
        plankWorld = glm::translate(plankWorld, glm::vec3(0.0f, flatEdgeHeight - 0.2f, z));
        plankWorld = glm::scale(plankWorld, glm::vec3(8.0f, 0.2f, plankHalfLength - 0.02f));
        plank->AddComponent(Components::Base{.world = plankWorld,
                                             .name = std::string("BridgePlank") + std::to_string(i),
                                             .inverseWorld = glm::inverse(plankWorld),
                                             .entityPtr = plank});
        plank->AddComponent(
            Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
        mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(plank);
        plank->UpdateBase();
        plank->AddComponent(geometryManager->InitCube());
        float mass = (i == 0 || i + 1 == plankCount) ? 0.0f : 2.0f;
        plankBodies[i] = mPhysicsSystem.CreateRigidBody(plank->GetComponent<Components::Base>(),
                                                        plank->GetComponent<Components::Mesh>(), mass);
        plank->AddComponent(plankBodies[i]);
        plank->AddComponent(Components::Renderable{.materialIndex = bridgeMaterialIndex});
        mEntities.push_back(plank);
        if (i > 0)
        {
            mPhysicsSystem.ConnectPointToPoint(plankBodies[i - 1], btVector3(6.5f, 0.0f, -plankHalfLength),
                                               plankBodies[i], btVector3(6.5f, 0.0f, plankHalfLength));
            mPhysicsSystem.ConnectPointToPoint(plankBodies[i - 1], btVector3(-6.5f, 0.0f, -plankHalfLength),
                                               plankBodies[i], btVector3(-6.5f, 0.0f, plankHalfLength));
        }
    }

    Entity *water = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);
    glm::mat4x4 waterWorld = glm::identity<glm::mat4x4>();
    waterWorld = glm::translate(waterWorld, glm::vec3(0.0f, 15.0f, -99.0f));
    waterWorld = glm::scale(waterWorld, glm::vec3(160.0f, 0.05f, 6.0f));
    water->AddComponent(Components::Base{.world = waterWorld,
                                         .name = std::string("WaterSurface"),
                                         .inverseWorld = glm::inverse(waterWorld),
                                         .entityPtr = water});
    water->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(water);
    water->UpdateBase();
    water->AddComponent(geometryManager->InitCube());
    water->AddComponent(Components::Renderable{.materialIndex = waterMaterialIndex});
    mEntities.push_back(water);

    return mEntities.back();
}

Entity *Game::AddControllableCube()
{
    auto *materialManager = Managers::MaterialManager::Get();
    Managers::MaterialManager::Material cubeMaterial;
    cubeMaterial.color = glm::vec4(0.1f, 0.35f, 1.0f, 1.0f);
    u32 materialIndex = materialManager->AddMaterial("controllable_cube", std::move(cubeMaterial));

    auto *geometryManager = Managers::GeometryManager::Get();
    Entity *cube = mEntityArena.Allocate(1, mRegistry.create(), mRegistry);
    glm::mat4x4 world = glm::identity<glm::mat4x4>();
    world = glm::translate(world, glm::vec3(0.0f, 23.5f, -99.0f));
    cube->AddComponent(Components::Base{.world = world,
                                        .name = std::string("ControllableCube"),
                                        .inverseWorld = glm::inverse(world),
                                        .entityPtr = cube});
    cube->AddComponent(
        Components::Update{.dirtyFrames = Constants::MAX_IN_FLIGHT_FRAMES, .bufferIndex = (u32)mEntities.size()});
    mRegistry.on_update<Components::Base>().connect<&Entity::UpdateBase>(cube);
    cube->UpdateBase();
    cube->AddComponent(geometryManager->InitCube());
    cube->AddComponent(mPhysicsSystem.CreateRigidBody(cube->GetComponent<Components::Base>(),
                                                      cube->GetComponent<Components::Mesh>(), 1.0f));
    cube->AddComponent(Components::Renderable{.materialIndex = materialIndex});
    mEntities.push_back(cube);
    mControlledCube = cube;
    return cube;
}

void Game::Update(float dt)
{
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
    if (application->IsKeyPressed(GLFW_KEY_W))
    {
        mCamera.MoveForward(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_S))
    {
        mCamera.MoveBackward(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_A))
    {
        mCamera.StrafeLeft(dt * cameraSpeed);
    }
    if (application->IsKeyPressed(GLFW_KEY_D))
    {
        mCamera.StrafeRight(dt * cameraSpeed);
    }

    btScalar moveX = 0.0f;
    btScalar moveZ = 0.0f;
    if (application->IsKeyPressed(GLFW_KEY_LEFT))
        moveX -= 1.0f;
    if (application->IsKeyPressed(GLFW_KEY_RIGHT))
        moveX += 1.0f;
    if (application->IsKeyPressed(GLFW_KEY_UP))
        moveZ -= 1.0f;
    if (application->IsKeyPressed(GLFW_KEY_DOWN))
        moveZ += 1.0f;
    if ((moveX != 0.0f || moveZ != 0.0f) && mControlledCube)
    {
        auto &controlledBody = mControlledCube->GetComponent<Components::RigidBody>();
        controlledBody.rigidBody->activate(true);
        controlledBody.rigidBody->applyCentralForce(btVector3(moveX * 10.0f, 0.0f, moveZ * 10.0f));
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

    constexpr size_t middleBridgePlankIndex = 3 + 10 / 2;
    auto &middleBridgeBody = mEntities[middleBridgePlankIndex]->GetComponent<Components::RigidBody>();
    if (application->IsKeyPressed(GLFW_KEY_COMMA))
    {
        middleBridgeBody.rigidBody->activate(true);
        middleBridgeBody.rigidBody->applyCentralImpulse(btVector3(0.0f, 1.0f, 0.0f));
    }
    else
    {
        middleBridgeBody.rigidBody->clearForces();
    }

    auto mouseMovement = application->GetMouseRelativePosition();
    mCamera.Pitch(mouseMovement.y);
    mCamera.Yaw(mouseMovement.x);

    /* Update the camera */
    if (mCamera.Update())
    {
        mBasicRenderSystem.UpdateCamera(mCamera);
        mHybridRenderSystem.UpdateCamera(mCamera);
    }

    mPhysicsSystem.Update(dt, mRegistry);
}

void Game::Render()
{
    auto &cmdList = mPerFrameResources[mCurrentFrame].commandList;
    auto &isCmdListDone = mPerFrameResources[mCurrentFrame].isCommandListDone;

    isCmdListDone.Wait();
    isCmdListDone.Reset();

    auto *accelerationStructures = Systems::AccelerateRendering::AccelerationStructures::Get();
    auto *geometryManager = Managers::GeometryManager::Get();

    cmdList.Begin();
    {
        accelerationStructures->Bake(cmdList, mCurrentFrame, mRegistry, mEntities.size(),
                                     &geometryManager->GetVertexBuffer(), &geometryManager->GetIndexBuffer());
        f32 backgroundColor[4] = {0.2f, 0.2f, 0.2f, 1.0f};
        cmdList.BeginRenderingOnBackbuffer(backgroundColor, &mDepthImage, false, &mMsaaColorImage);
        // mBasicRenderSystem.Render(cmdList, mCurrentFrame, mRegistry, mEntities.size());
        mHybridRenderSystem.Render(cmdList, mCurrentFrame, mRegistry, mEntities.size());
        mBatchRenderer.Render(cmdList, mCamera);
        cmdList.EndRendering();
    }
    cmdList.End();

    cmdList.SubmitToScreen(isCmdListDone);

    /* Finish the frame and update the dirty flag */
    mCurrentFrame = (mCurrentFrame + 1) % Constants::MAX_IN_FLIGHT_FRAMES;
    mUpdateFrameSystem.Update(mRegistry);
}
