#include "Physics.h"
#include "BulletCollision/CollisionShapes/btBoxShape.h"
#include "BulletCollision/CollisionShapes/btCollisionShape.h"
#include "BulletCollision/CollisionShapes/btHeightfieldTerrainShape.h"
#include "BulletDynamics/Dynamics/btRigidBody.h"
#include "Check.h"
#include "Gameplay/Components/RigidBody.h"
#include "Gameplay/Game.h"
#include "LinearMath/btDefaultMotionState.h"
#include "LinearMath/btTransform.h"
#include "entt/entity/fwd.hpp"

#include <cmath>
#include <glm/gtc/type_ptr.hpp>
#include <glm/gtx/matrix_decompose.hpp>

namespace Systems
{
Physics::Physics()
{
    mDefaultCollisionConfiguration = std::make_unique<btDefaultCollisionConfiguration>();
    mDispatcher = std::make_unique<btCollisionDispatcher>(mDefaultCollisionConfiguration.get());
    mBroadphaseInterface = std::make_unique<btDbvtBroadphase>();
    mSolver = std::make_unique<btSequentialImpulseConstraintSolver>();
    mWorld = std::make_unique<btDiscreteDynamicsWorld>(mDispatcher.get(), mBroadphaseInterface.get(), mSolver.get(),
                                                       mDefaultCollisionConfiguration.get());

    mWorld->setGravity(btVector3(0.0f, -10.0f, 0.0f));
}

Physics::~Physics()
{
    for (auto const &constraint : mConstraints)
        mWorld->removeConstraint(constraint.get());
    mConstraints.clear();
    mWorld.reset();
    mDispatcher.reset();
}

Components::RigidBody Physics::CreateRigidBody(Components::Base const &base, Components::Mesh const &mesh, float mass)
{
    CHECK_FATAL(mesh.path == "cube", "As of right now only cubes can be used to create rigid bodies");

    std::unique_ptr<btCollisionShape> collisionShape = std::make_unique<btBoxShape>(btVector3(1.0f, 1.0f, 1.0f));

    btTransform startTransform;
    if (false)
    {
        /* TODO: When physics debugging is available, check why this doesn't
         * work */
        const float *worldMatrix = glm::value_ptr(base.world);
        startTransform.setFromOpenGLMatrix(worldMatrix);
    }

    btVector3 localInertia = btVector3(0.0f, 0.0f, 0.0f);

    {
        glm::vec3 scale, translation, skew;
        glm::quat rotation;
        glm::vec4 perspective;

        CHECK_FATAL(glm::decompose(base.world, scale, rotation, translation, skew, perspective),
                    "Could not decompose matrix");

        startTransform.setIdentity();
        startTransform.setOrigin(btVector3(translation.x, translation.y, translation.z));
        collisionShape->setLocalScaling(btVector3(scale.x, scale.y, scale.z));
    }
    if (mass != 0.0f)
        collisionShape->calculateLocalInertia(mass, localInertia);

    std::unique_ptr<btDefaultMotionState> motionState = std::make_unique<btDefaultMotionState>(startTransform);

    btRigidBody::btRigidBodyConstructionInfo rigidBodyInfo(mass, motionState.get(), collisionShape.get(), localInertia);
    std::unique_ptr<btRigidBody> rigidBody = std::make_unique<btRigidBody>(rigidBodyInfo);

    mWorld->addRigidBody(rigidBody.get());

    Components::RigidBody result;
    {
        result.rigidBody = rigidBody.get();
        result.collisionShape = collisionShape.get();
        result.motionState = motionState.get();
        result.mass = mass;
    }

    mRigidBodies.emplace_back(std::move(rigidBody));
    mCollisionShapes.emplace_back(std::move(collisionShape));
    mDefaultMotionStates.emplace_back(std::move(motionState));

    return result;
}

void Physics::ConnectPointToPoint(Components::RigidBody const &bodyA, btVector3 const &pivotA,
                                  Components::RigidBody const &bodyB, btVector3 const &pivotB)
{
    auto constraint = std::make_unique<btPoint2PointConstraint>(
        *bodyA.rigidBody, *bodyB.rigidBody, pivotA, pivotB);
    mWorld->addConstraint(constraint.get(), true);
    mConstraints.emplace_back(std::move(constraint));
}

Components::RigidBody Physics::CreateHeightfieldRigidBody(Components::Base const &base, int width, int length,
                                                          float const *heightData, float minHeight, float maxHeight,
                                                          float horizontalScale, float verticalScale,
                                                          bool rotate180Y)
{
    CHECK_FATAL(width >= 2 && length >= 2, "Heightfield dimensions must be at least 2x2");
    CHECK_FATAL(heightData != nullptr, "Heightfield sample data is null");
    CHECK_FATAL(std::isfinite(minHeight) && std::isfinite(maxHeight) && minHeight <= maxHeight,
                "Heightfield height range is invalid");
    for (int i = 0; i < width * length; ++i)
        CHECK_FATAL(std::isfinite(heightData[i]), "Heightfield sample ", i, " is not finite");

    float heightOffset = (minHeight + maxHeight) * 0.5f;
    auto collisionShape = std::make_unique<btHeightfieldTerrainShape>(
        width, length, heightData, minHeight, maxHeight, 1, false);
    collisionShape->setLocalScaling(btVector3(horizontalScale, verticalScale, horizontalScale));

    btTransform transform;
    transform.setIdentity();
    btQuaternion orientation = rotate180Y ? btQuaternion(btVector3(0, 1, 0), SIMD_PI) : btQuaternion::getIdentity();
    transform.setRotation(orientation);
    btVector3 localCenter((width - 1) * horizontalScale * 0.5f, heightOffset * verticalScale,
                          (length - 1) * horizontalScale * 0.5f);
    btVector3 basePosition(base.world[3].x, base.world[3].y, base.world[3].z);
    btMatrix3x3 rotationMatrix(orientation);
    transform.setOrigin(basePosition + rotationMatrix * localCenter);

    auto motionState = std::make_unique<btDefaultMotionState>(transform);
    btRigidBody::btRigidBodyConstructionInfo info(0.0f, motionState.get(), collisionShape.get());
    auto rigidBody = std::make_unique<btRigidBody>(info);
    mWorld->addRigidBody(rigidBody.get());

    Components::RigidBody result{rigidBody.get(), collisionShape.get(), motionState.get(), 0.0f};
    mRigidBodies.emplace_back(std::move(rigidBody));
    mCollisionShapes.emplace_back(std::move(collisionShape));
    mDefaultMotionStates.emplace_back(std::move(motionState));
    return result;
}

void Physics::Update(float dt, entt::registry &registry)
{
    mWorld->stepSimulation(dt);
    if (Game::Get()->GetGameState().isDeveloper)
    {
        mWorld->debugDrawWorld();
    }

    auto rigidBodies = registry.view<Components::Base, Components::RigidBody>();
    for (auto [entity, base, rigidBody] : rigidBodies.each())
    {
        btTransform transform;
        rigidBody.rigidBody->getMotionState()->getWorldTransform(transform);
        if (rigidBody.rigidBody->isActive())
        {
            float floatWorld[16];
            transform.getOpenGLMatrix(floatWorld);

            registry.patch<Components::Base>(entity,
                                             [&](Components::Base &base) {
                                                 glm::mat4 world = glm::make_mat4(floatWorld);
                                                 btVector3 const &bulletScale = rigidBody.collisionShape->getLocalScaling();
                                                 glm::vec3 scale(bulletScale.x(), bulletScale.y(), bulletScale.z());
                                                 base.world = world * glm::scale(glm::mat4(1.0f), scale);
                                             });
        }
    }
}
} // namespace Systems
