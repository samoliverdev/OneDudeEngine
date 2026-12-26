#include "CharacterMovement.h"
#include <OD/Core/Input.h>
#include <OD/Core/Time.h>
#include <OD/Scene/Scene.h>
#include <OD/Physics/PhysicsSystem.h>
#include <cmath>

namespace Standard{

void CharacterMovement::OnStart(RigidbodyComponent& rb){
    hasStarted = true;
    //rb.SetAngularFactor(Vector3(0, 0, 0));
    rb.Constraints(RigidbodyConstraints::TranslationX | RigidbodyConstraints::TranslationY | RigidbodyConstraints::TranslationZ | RigidbodyConstraints::RotationY);
}

float CharacterMovement::GetAxisHorizontal(){
    if(!keyboardInput) return 0.0f;
    float x = Input::IsKey(KeyCode::D) ? 1 : 0;
    float y = Input::IsKey(KeyCode::A) ? 1 : 0;
    return math::clamp(x - y, -1.0f, 1.0f);
}

float CharacterMovement::GetAxisVertical(){
    if(!keyboardInput) return 0.0f;
    float x = Input::IsKey(KeyCode::W) ? 1 : 0;
    float y = Input::IsKey(KeyCode::S) ? 1 : 0;
    return math::clamp(x - y, -1.0f, 1.0f);
}

void CharacterMovement::OnFixedUpdate(Scene& scene, Entity entity, TransformComponent trans, RigidbodyComponent& rb){
    if(enable == false) return; 

    PhysicsSystem* physics = scene.GetSystem<PhysicsSystem>();

    /*RayResult hit;
    if(scene.GetSystem<PhysicsSystem>()->Raycast(rb.Position() + Vector3Up * 0.1f, Vector3Down * 0.25f, hit)){
        //LogInfo("Hitting: %s", scene.GetComponent<InfoComponent>(hit.entity).name.c_str());
        onGround = true;
        groundNormal = hit.hitNormal;
    } else {
        onGround = false;
        groundNormal = Vector3Up;
    }*/

    int groundRaysCount = 0;
    const LayerMask groundLayers{AllLayersMask};
    auto CastGroundRay = [&](Vector3 pos, Vector3 dir){
        RayResult hit;
        if(physics->RaycastIgnoreEntity(pos, dir, hit, groundLayers, entity, true)){
            const float normalLengthSquared = math::length2(hit.hitNormal);
            if(!std::isfinite(normalLengthSquared) || normalLengthSquared <= 1e-12f) return;
            groundRaysCount += 1;
            groundNormal = hit.hitNormal / std::sqrt(normalLengthSquared);
        }
    };

    CastGroundRay(rb.Position() + Vector3Up * 0.1f, Vector3Down * 0.25f);

    bool onSlop = math::dot(groundNormal, Vector3Up) < 0.9f;
    //LogInfo("onSlop: %s Normal: (%g, %g, %g), Dot: %g", onSlop ? "true" : "false", groundNormal.x, groundNormal.y, groundNormal.z, math::dot(groundNormal, Vector3Up));

    if(groundRaysCount > 0) CastGroundRay((rb.Position() + trans.Forward() * 0.5f) + Vector3Up, Vector3Down * 2.0f);

    onGround = groundRaysCount > 0;
    
    if(isNotOnGroundTimer > 0){
        isNotOnGroundTimer -= Time::FixedDelta();// Time::DeltaTime();
        onGround = false;
    }
    
    if(handleInputs){
        const Entity cameraEntity = inputCamera == EntityNull ? scene.GetMainCamera() : inputCamera;
        TransformComponent& cam = scene.GetComponent<TransformComponent>(cameraEntity);
        Vector2 input(GetAxisHorizontal(), GetAxisVertical());
        const bool useAnalog = input.x == 0.0f && input.y == 0.0f;
        if(useAnalog) input = analogMoveInput;
        moveDir = cam.Right() * input.x + cam.Back() * input.y;
        moveDir.y = 0.0f;
        moveDir = math::normalizeSafe(moveDir);
        if(useAnalog) moveDir *= math::min(math::length(input), 1.0f);

        if(moveType == MoveType::Free){
            lookDir = moveDir;
            lookDir.y = 0;
            lookDir = math::normalizeSafe(lookDir);
        }

        if(moveType == MoveType::Strafe){
            lookDir = cam.Back();
            lookDir.y = 0;
            lookDir = math::normalizeSafe(lookDir);
        }
    }

    Vector3 velocity;

    auto ProjectOnPlane = [](const glm::vec3& vector, const glm::vec3& planeNormal){
        // Ensure the plane normal is normalized
        glm::vec3 normalizedNormal = glm::normalize(planeNormal);
        
        // Calculate the projection of vector onto the plane normal
        float dot = glm::dot(vector, normalizedNormal);
        
        // Subtract the projection component from the original vector
        // This gives us the vector component that's perpendicular to the normal
        return vector - (dot * normalizedNormal);
    };

    bool stickToTheFloor = math::length(moveDir) > 0.01f || lastStickToTheFloor == true;
    lastStickToTheFloor = math::length(moveDir) > 0.01f;

    auto MoveOnNormal = [&](){
        velocity = rb.Velocity();
        velocity.x = moveDir.x * moveSpeed;
        velocity.z = moveDir.z * moveSpeed;
    };

    auto MoveOnSlop = [&](){
        //Vector3 alignedMoveDir = math::normalizeSafe(moveDir - groundNormal * math::dot(moveDir, groundNormal));
        Vector3 alignedMoveDir = moveDir; //(moveDir, groundNormal);
        //velocity = rb.Velocity();
        velocity = alignedMoveDir * moveSpeed;
        velocity.y = -2.0f;
        velocity = ProjectOnPlane(velocity, groundNormal);
        //velocity += Vector3Down * 8.0f; // stick force
    };

    //if(onGround && stickToTheFloor && math::length2(moveDir) > (0.1f*0.1f)){
    if(onGround /*&& stickToTheFloor*/ && !jumpRequested /*&& math::length2(moveDir) > (0.1f*0.1f)*/){
        //bool onSlop = true; //math::dot(groundNormal, Vector3Up) < 0.85f;
        if(onSlop){
            MoveOnSlop();
        } else {
            MoveOnNormal();
        }
    } else {
        MoveOnNormal();
    }

    if(jumpRequested && onGround){
        jumpRequested = false;
        onGround = false;

        // Remove downward velocity before jumping
        Vector3 vel = rb.Velocity();
        if(vel.y < 0.0f) vel.y = 0.0f;

        // Apply impulse
        vel.y += jumpForce;
        rb.Velocity(vel);

        // Optional: disable stick to floor for a short time
        lastStickToTheFloor = false;
        isNotOnGroundTimer = 0.2f;
    }

    if(math::length2(moveDir) < (0.1f*0.1f) && onGround && onSlop){
        rb.LinearDamping(100);
    } else {
        rb.LinearDamping(0);
    }

    /*if(onGround && math::length2(moveDir) < (0.1f*0.1f)){
        rb.ApplyForce(-ProjectOnPlane(Vector3Down * rb.Mass() * 9.81f, groundNormal));
    }*/

    // Work great, but has slide
    /*float acceleration = 10;
    Vector3 deltaVel = velocity - rb.Velocity();
    Vector3 force = deltaVel * acceleration * rb.Mass();
    rb.ApplyForce(force);*/

    // Work great without slide
    float kp = 10.0f;   // acceleration
    float kd = 1.0f;    // damping
    Vector3 deltaVel = velocity - rb.Velocity();
    Vector3 force = deltaVel * kp * rb.Mass() - rb.Velocity() * kd * rb.Mass();
    if(enableMovement && std::isfinite(force.x) && std::isfinite(force.y) && std::isfinite(force.z)){
        rb.ApplyForce(force);
    }

    /*// Clean Slide
    const float stopEpsilon = 0.05f;
    if(math::length(rb.Velocity()) < stopEpsilon){
        rb.Velocity(Vector3Zero);
    }*/

    auto extraGravity = physics->GetGravity() * 2.0f; //20.0f; // tweak (20–60 usually feels good)
    if(!onGround){
        rb.ApplyForce(/*Vector3Down **/ extraGravity * rb.Mass());
    }

    if(moveType == MoveType::Free){
        if(math::length(moveDir) > 0.001f && enableRotation){
            rb.Rotation(
                math::slerp(rb.Rotation(), math::quatLookAt(-math::normalizeSafe(moveDir), Vector3Up), freeTurnSpeed * Time::FixedDelta())
            );
        }
    }

    if(moveType == MoveType::Strafe){
        if (math::length(lookDir) > 0.001f && enableRotation){
            rb.Rotation(
                math::slerp(rb.Rotation(), math::quatLookAt(-lookDir, Vector3Up), strafeTurnSpeed * Time::FixedDelta())
            );
        }
    }
}

}
