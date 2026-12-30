#pragma once
// What B21_Vehicles tells other B21 mods through fusionframework::api (Api.h): who rides which vehicle. B21_Vehicles
// publishes it at plugin load; callers find it at kGameDataReady or later and do without it when it is missing.
// Append fields only, and read them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

enum B21Vehicles_Seat : std::int32_t {
    B21Vehicles_Driver = 1,     // at the controls: the player, or an NPC driving their own vehicle
    B21Vehicles_Passenger = 2,  // riding along (a pillion too)
    B21Vehicles_Gunner = 3,     // at a door gun
};

struct B21Vehicles_Riding
{
    std::uint32_t vehicle;  // the vehicle's reference form ID
    std::int32_t seat;      // B21Vehicles_Seat
};

// A raider column: armored vehicles with raiders on a line the caller lays along a road. There is one at a time. Until one
// of them notices the player they leave them alone.

// In the coordinates of the player's worldspace, game units.
struct B21Vehicles_Point
{
    float x, y, z;
};

struct B21Vehicles_ColumnVehicle
{
    // Form ID of the vehicle's furniture. Raiders come in these of B21_Vehicles.esp: the motorcycle 000801, the truck
    // 000854, the pickup 000821 and the Raider Monowheel 000DF1.
    std::uint32_t base;
    // Where it stands on the line, and how far to the right of it (below 0: to the left), seen in the direction of travel, it
    // drives all the way.
    float along, right;
};

enum B21Vehicles_ColumnState : std::int32_t {
    // Nobody is on the line: none was sent, or every vehicle is gone from it again.
    B21Vehicles_ColumnNone = 0,
    // They stand where they were placed until every raider sits. That takes a second or so. Then the state is Driving, or
    // Fighting at once if something below happens before. After 10 seconds all are taken away, and the state is None.
    B21Vehicles_ColumnBoarding = 1,
    B21Vehicles_ColumnDriving = 2,
    // The player hit one of them or is within their notice: 3000 units, 1000 if sneaking, and in sight of them, or, when
    // one of them is lost (kB21VehiclesColumnLost), in sight or not. They are an ordinary gang now, which B21_Vehicles
    // looks after and dismissColumn leaves alone. The state stays until the next column is sent or a game is loaded, even
    // after the last of them is gone.
    B21Vehicles_ColumnFighting = 3,
};

// What column() gives for a vehicle that has no place on the line: not, or no longer, on it (in the state Fighting it is
// still in the world), or placed while its model is still loading.
inline constexpr float kB21VehiclesColumnGone = -1, kB21VehiclesColumnLoading = -2;
// Its driver is dead or it is a wreck; it stays where it is and is no longer on the line. So is one that is flooded or whose
// raiders got off because raider encounters were switched off. B21_Vehicles removes it once the player has left it behind.
inline constexpr float kB21VehiclesColumnLost = -3;

struct B21Vehicles_Api
{
    std::uint32_t size;
    // Any thread, as of the last frame: true and `out` filled while the actor sits in a vehicle's seat; false on foot,
    // and for the player standing on a ship's deck.
    bool (*riding)(std::uint32_t actorFormID, B21Vehicles_Riding* out);
    // Game thread, after death prevention and before selecting a reviver. Seated companions are restrained
    // until they leave their vehicle, which otherwise excludes them from the search.
    void (*preparePlayerDown)();
    // Called on the game thread just before a connected-world move. False keeps the player and vehicle here.
    bool (*prepareCrossing)(std::uint32_t destination);
    // The four below: game thread. Distances along the line count from its first point and are measured level (x and y).

    // Whether raiders may come in these vehicles now: the player allows raider encounters, no other gang is about, there is
    // a driver for each vehicle (eight raiders at most ride at once), and the player is level 5 or higher, outdoors in
    // country where gangs ride, on foot or in a ground vehicle, and in no fight, settlement, scene or conversation.
    // True also keeps other gangs away for the next three minutes.
    bool (*callColumn)(const std::uint32_t* bases, std::uint32_t count);
    // Places the vehicles, the first in front, exactly at their `along` and `right`, armored for the player's level (the
    // monowheel has no plates), with their raiders beside them, on the side towards the line. Then the state is Boarding.
    // The line leads in the direction of travel, has at least two points and is copied. Its z is the height of the road's
    // surface. `speed` is in game units a second, 700 at most.
    // False, with nothing changed: raiders may not come after all (callColumn), a column is on the line already, a place is
    // blocked, flooded, steeper than 0.4 (rise per unit) or has bumps of more than 15 units under the vehicle, or the road
    // is not loaded, which means a surface within 60 units of the line's z at every place and every 300 units from the last
    // vehicle to 1500 ahead of the first, or to the end of the line. Other places on the line may do.
    bool (*sendColumn)(const B21Vehicles_ColumnVehicle* vehicles, std::uint32_t count, const B21Vehicles_Point* line, std::uint32_t points,
        float speed);
    // The state, and in `along` how far each vehicle has come, in sendColumn's order (null and 0: the state alone). Without
    // a column on the line, in the state Fighting too, every vehicle is kB21VehiclesColumnGone. Those who fight are still
    // there, so look at the state first. One that was kB21VehiclesColumnLost stays so until the next column is sent or a game is loaded.
    // While Boarding, kB21VehiclesColumnLoading turns into the vehicle's place in the frame its model is in the scene.
    // While Driving, one that finds no road within 60 units of the line's z 900 ahead of it, or unloads, is taken away with
    // its raiders and is kB21VehiclesColumnGone from then on. So is one that has been over 10000 units from the player for a
    // minute, its raiders too. The others drive on. After the last one the state is None.
    // One that loses its driver to somebody else than the player, who is not within their notice, is kB21VehiclesColumnLost
    // from then on. The others drive on round it, on the verge too if need be; one that cannot get past is stuck.
    // Each keeps its distance to one in its way, but one may pass another in the next lane: `along` tells who is in front,
    // not the order. They stop at the end of the line, the first about 250 units before it and the others as far behind as
    // they started, and wait there until dismissColumn. One that is stuck, after half a minute or so, makes them all fight, or,
    // while the player is over 3000 units away and sees none of them, all go and the state is None. Once one is lost, only a
    // player within their notice makes them fight then. Else they stand until the player sees none of them, and all but the
    // lost go.
    B21Vehicles_ColumnState (*column)(float* along, std::uint32_t count);
    // Takes away the vehicles and raiders of a column that is Boarding or Driving, all but the lost vehicles and raiders who
    // were shot on the way: they stay. Nothing happens in the other states.
    // A column on the line is not kept in a save either: after loading it is gone and the state is None.
    void (*dismissColumn)();
    // Crews: somebody the caller placed at the wheel and the gun of an armored vehicle the caller placed, for a fight between
    // others. Both references stay the caller's, who also removes them. The four below: game thread.

    // Whether somebody can fight from this vehicle (form ID of its furniture) now: it has a gun and wheels or tracks, the
    // player allows raider encounters and vehicle health, and there is a driver to spare.
    bool (*mayCrew)(std::uint32_t base);
    // Seats the driver as soon as both are in the scene, and paints the vehicle by the name of one of its paints (null: as it
    // is). They stay within 7500 units of the place where they got in. Once it is a wreck its driver gets off and is free.
    // riding() tells whether they sit. False: not a vehicle that mayCrew allows, or not an actor.
    // Not kept in a save. Loading a game ends every crew.
    bool (*sendCrew)(std::uint32_t vehicle, std::uint32_t driver, const char* paint);
    // Whom they fight from now on: the nearest of these actors in sight, or else the nearest. The player is among them by
    // themselves as long as the driver is hostile to them. With nobody left they stop.
    void (*crewFoes)(std::uint32_t vehicle, const std::uint32_t* actors, std::uint32_t count);
    // Before the caller removes them: the driver is let go where they are.
    void (*dismissCrew)(std::uint32_t vehicle);
    // Orders into a vehicle, for B21_Teams: a member of the player's team walks to it and takes the wheel, else a gun, else a
    // seat, and stays in it. The three below: game thread.

    // Whether this reference is a vehicle to offer the order for: any but trains and traders', also one that orderAboard
    // refuses with a notice.
    bool (*mayOrder)(std::uint32_t vehicle);
    // False, after a notice on the HUD that says why: they cannot go into it. True: set B21_Teams_av_Drives (B21_Teams.esp
    // 000811) to 1 within 5 seconds and let them no longer wait. The order lasts until that value is no longer 1 or they
    // are told to wait. B21_Vehicles sets it to 0 itself when the vehicle is lost or they cannot get to it. Kept in the save.
    bool (*orderAboard)(std::uint32_t actor, std::uint32_t vehicle);
    // The vehicle they were ordered into, on their way to it or aboard. 0: none.
    std::uint32_t (*orderedInto)(std::uint32_t actor);
};

inline constexpr const char* kB21VehiclesApi = "B21_Vehicles";
