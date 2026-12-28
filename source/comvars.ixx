module;

#include <common.hxx>
#include <D3D9Types.h>
#include <mutex>

export module comvars;

import common;

#define VALIDATE_SIZE(struc, size) static_assert(sizeof(struc) == size, "Invalid structure size of " #struc)

export enum GameLanguage
{
    eLANG_AMERICAN,
    eLANG_FRENCH,
    eLANG_GERMAN,
    eLANG_ITALIAN,
    eLANG_SPANISH,
    eLANG_RUSSIAN,
    eLANG_JAPANESE,
};

export enum eCamMode
{
    CAM_SKELETON = 0,
    CAM_FOLLOW_PED = 1,
    CAM_FOLLOW_VEHICLE = 2,
    CAM_INTERP = 3,
    CAM_SHAKE = 4,
    CAM_FINAL = 5,
    CAM_SCRIPT = 6,
    CAM_GAME = 7,
    CAM_TRANS = 8,
    CAM_AIM_WEAPON = 9,
    CAM_BUSTED = 10,
    CAM_PHOTO = 11,
    CAM_IDLE = 12,
    CAM_2_PLAYER = 13,
    CAM_SCRIPTED = 14,
    CAM_CUTSCENE = 15,
    CAM_WASTED = 16,
    CAM_1ST_PERSON = 17,
    CAM_2_PLAYER_VEH = 18,
    CAM_AIM_WEAPON_VEH = 19,
    CAM_VIEWPORTS = 20,
    CAM_HISTORY = 21,
    CAM_CINEMATIC = 22,
    CAM_CINEMATIC_HELI_CHASE = 23,
    CAM_CINEMATIC_CAM_MAN = 24,
    CAM_SPLINE = 25,
    CAM_CINEMATOGRAPHY = 26,
    CAM_FPS_WEAPON = 27,
    CAM_FIRE_TRUCK = 28,
    CAM_RADAR = 29,
    CAM_WEAPON_AIMING = 30,
    CAM_ANIMATED = 31,
    CAM_INTERMEZZO = 32,
    CAM_VIEW_SEQ = 33,
    CAM_VIEWFIND = 34,
    CAM_PLAYER_SETTINGS = 35,
    CAM_CINEMATIC_VEH_OFFSET = 36,
    CAM_REPLAY = 37,
    CAM_FREE = 38,
    CAM_DEBUG = 39,
    CAM_MARKET = 40,
    CAM_SECTOR = 41,
    NUM_CAM_MODES,
};

export enum eVehicleType
{
    VEHICLETYPE_AUTOMOBILE = 0x0,
    VEHICLETYPE_BIKE = 0x1,
    VEHICLETYPE_BOAT = 0x2,
    VEHICLETYPE_TRAIN = 0x3,
    VEHICLETYPE_HELI = 0x4,
    VEHICLETYPE_PLANE = 0x5,
};

export enum class TaskID : int32_t
{
    TaskSimpleMovePlayer = 2,
    TaskComplexPlayerOnFoot = 4,
    TaskComplexPlayerGun = 6,
    TaskComplexPlayerPlaceCarBomb = 7,
    TaskComplexPlayerIdles = 8,
    TaskComplexMedicTreatInjuredPed = 100,
    TaskComplexTreatAccident = 101,
    TaskComplexDriveFireTruck = 107,
    TaskComplexUseWaterCannon = 109,
    TaskSimpleAssessInjuredPed = 111,
    TaskComplexMedicDriver = 112,
    TaskComplexMedicPassenger = 113,
    TaskComplexMedicWandering = 113,
    TaskComplexPlayerSettingsTask = 115,
    TaskSimpleNone = 200,
    TaskSimpleSetCharCombatDecisionMaker = 200,
    TaskSimpleLeaveGroup = 200,
    TaskSimplePause = 202,
    TaskSimplePauseSystemTimer = 202,
    TaskSimpleStandStill = 203,
    TaskSimpleGetUp = 205,
    TaskComplexGetUpAndStandStill = 206,
    TaskSimpleFall = 207,
    TaskComplexFallAndGetUp = 208,
    TaskSimpleJumpLaunch = 210,
    TaskComplexJump = 211,
    TaskSimpleDie = 212,
    TaskComplexDie = 217,
    TaskSimpleDead = 218,
    TaskSimpleTired = 219,
    TaskSimpleSitDown = 220,
    TaskComplexSitIdle = 221,
    TaskSimpleStandUp = 222,
    TaskComplexSitDownThenIdleThenStandUp = 223,
    TaskComplexHitResponse = 230,
    TaskComplexUseEffect = 233,
    TaskComplexWaitAtAttractor = 234,
    TaskComplexUseAttractor = 235,
    TaskComplexWaitForDryWeather = 236,
    TaskComplexWaitForBus = 237,
    TaskSimpleWaitForBus = 238,
    TaskSimpleJumpInAir = 241,
    TaskSimpleJumpLand = 242,
    TaskComplexSequence = 244,
    TaskComplexOnFire = 250,
    TaskSimpleClimb = 254,
    TaskComplexInWater = 268,
    TaskSimpleTriggerLookAt = 269,
    TaskSimpleClearLookAt = 270,
    TaskSimpleSetCharDecisionMaker = 271,
    TaskComplexUseSequence = 273,
    TaskComplexInjuredOnGround = 278,
    TaskSimplePathfindProblem = 280,
    TaskSimpleDoNothing = 281,
    TaskSimpleMoveStandStill = 282,
    TaskSimpleMoveDoNothing = 283,
    TaskSimpleMoveNone = 284,
    TaskComplexControlMovement = 285,
    TaskComplexMoveSequence = 286,
    TaskComplexClimbLadder = 287,
    TaskSimpleClimbLadder = 288,
    TaskComplexClimbLadderFully = 289,
    TaskComplexMoveAroundCoverPoints = 290,
    TaskSimplePlayRandomAmbients = 291,
    TaskSimpleMovePathfindProblem = 292,
    TaskSimpleMoveInAir = 293,
    TaskSimpleNetworkClone = 294,
    TaskSimpleInjuredOnGroundTransition = 295,
    TaskComplexUseClimbOnRoute = 296,
    TaskComplexUseDropDownOnRoute = 297,
    TaskComplexUseLadderOnRoute = 298,
    TaskSimpleSay = 301,
    TaskSimpleShakeFist = 302,
    TaskSimpleAffectSecondaryBehaviour = 306,
    TaskSimplePickUpObject = 312,
    TaskSimplePutDownObject = 313,
    TaskComplexPickUpObject = 314,
    TaskComplexPickUpAndCarryObject = 315,
    TaskSimpleOpenDoor = 317,
    TaskSimpleShovePed = 318,
    TaskSimpleSwapWeapon = 319,
    TaskComplexShockingEventWatch = 321,
    TaskComplexShockingEventFlee = 322,
    TaskComplexShockingEventGoto = 323,
    TaskComplexShockingEventHurryAway = 324,
    TaskSimplePutOnHelmet = 325,
    TaskSimpleTakeOffHelmet = 326,
    TaskComplexCarReactToVehicleCollision = 327,
    TaskComplexReactToRanPedOver = 328,
    TaskComplexCarReactToVehicleCollisionGetOut = 329,
    TaskComplexStationaryScenario = 350,
    TaskComplexSeatedScenario = 351,
    TaskComplexWanderingScenario = 352,
    TaskComplexDrivingScenario = 353,
    TaskComplexMoveBetweenPointsScenario = 354,
    TaskComplexChatScenario = 355,
    TaskComplexWaitForSeatToBeFree = 356,
    TaskComplexWaitForMyCarToStop = 357,
    TaskComplexWaitForDoorToBeOpen = 358,
    TaskComplexDriveWanderForTime = 359,
    TaskComplexWaitForTime = 360,
    TaskComplexWaitTillItsOkToStop = 360,
    TaskComplexGetInCarScenario = 361,
    TaskComplexWalkWithPedScenario = 362,
    TaskComplexMobileChatScenario = 363,
    TaskSimpleSayAudio = 364,
    TaskComplexPoliceSniperScenario = 365,
    TaskComplexMobileMakeCall = 366,
    TaskComplexWaitForSteppingOut = 367,
    TaskSimpleRunDictAnim = 400,
    TaskSimpleRunNamedAnim = 401,
    TaskSimpleHitFromBack = 403,
    TaskSimpleHitFromFront = 404,
    TaskSimpleHitFromLeft = 405,
    TaskSimpleHitFromRight = 406,
    TaskSimpleHitWall = 411,
    TaskSimpleCower = 412,
    TaskSimpleHandsUp = 413,
    TaskSimpleDuck = 415,
    TaskComplexMelee = 431,
    TaskSimpleMoveMeleeMovement = 432,
    TaskSimpleMeleeActionResult = 433,
    TaskSimpleHitHead = 500,
    TaskComplexEvasiveStep = 502,
    TaskComplexWalkRoundCarWhileWandering = 508,
    TaskComplexWalkRoundFire = 514,
    TaskComplexStuckInAir = 515,
    TaskComplexMove_StepAwayFromCollisionObjects = 516,
    TaskComplexWalkRoundEntity = 517,
    TaskSimpleSidewaysDive = 519,
    TaskComplexInvestigateDeadPed = 600,
    TaskComplexReactToGunAimedAt = 601,
    TaskComplexExtinguishFires = 604,
    TaskComplexAvoidPlayerTargetting = 605,
    TaskComplexStealCar = 702,
    TaskComplexLeaveCarAndFlee = 706,
    TaskComplexLeaveCarAndWander = 707,
    TaskComplexScreamInCarThenLeave = 708,
    TaskComplexCarDriveBasic = 709,
    TaskComplexDriveToPoint = 710,
    TaskComplexCarDriveWander = 711,
    TaskComplexLeaveAnyCar = 714,
    TaskComplexGetOffBoat = 716,
    TaskComplexEnterAnyCarAsDriver = 717,
    TaskComplexCarDriveTimed = 719,
    TaskComplexDrivePointRoute = 721,
    TaskComplexCarSetTempAction = 723,
    TaskComplexCarDriveMission = 724,
    TaskComplexCarDrive = 725,
    TaskComplexCarDriveMissionFleeScene = 726,
    TaskComplexCarDriveMissionKillPed = 729,
    TaskComplexPlayerDrive = 732,
    TaskComplexNewGetInVehicle = 734,
    TaskComplexOpenVehicleDoor = 735,
    TaskComplexClimbIntoVehicle = 736,
    TaskComplexClearVehicleSeat = 737,
    TaskComplexNewExitVehicle = 738,
    TaskComplexShuffleBetweenSeats = 739,
    TaskComplexGangDriveby = 740,
    TaskComplexCloseVehicleDoor = 741,
    TaskComplexBackOff = 742,
    TaskComplexBeArrestedAndDrivenAway = 743,
    TaskComplexArrestedAIPedAndDriveAway = 744,
    TaskComplexGoToCarDoorAndStandStill = 800,
    TaskSimpleCarAlign = 801,
    TaskSimpleCarOpenDoorFromOutside = 802,
    TaskSimpleCarOpenLockedDoorFromOutside = 803,
    TaskSimpleCarCloseDoorFromInside = 805,
    TaskSimpleCarCloseDoorFromOutside = 806,
    TaskSimpleCarGetIn = 807,
    TaskSimpleCarShuffle = 808,
    TaskSimpleCarSetPedInVehicle = 811,
    TaskSimpleCarGetOut = 813,
    TaskSimpleCarJumpOut = 814,
    TaskSimpleCarSetPedOut = 816,
    TaskSimpleCarSlowDragPedOut = 820,
    TaskSimpleCarSlowBeDraggedOut = 821,
    TaskSimpleSetPedAsAutoDriver = 827,
    TaskSimpleWaitUntilPedIsOutCar = 829,
    TaskSimpleCreateCarAndGetIn = 832,
    TaskSimpleStartCar = 835,
    TaskSimpleShunt = 836,
    TaskSimpleSmashCarWindow = 838,
    TaskSimpleThrowGrenadeFromVehicle = 839,
    TaskSimpleMoveGoToPoint = 900,
    TaskComplexGoToPointShooting = 901,
    TaskSimpleMoveAchieveHeading = 902,
    TaskComplexMoveGoToPointAndStandStill = 903,
    TaskComplexGoToPointAndStandStillTimed = 903,
    TaskComplexMoveFollowPointRoute = 905,
    TaskComplexMoveSeekEntity = 907,
    TaskComplexSmartFleePoint = 910,
    TaskComplexSmartFleeEntity = 911,
    TaskComplexWanderStandard = 912,
    TaskComplexWander = 912,
    TaskComplexWanderFlee = 912,
    TaskComplexWanderMedic = 912,
    TaskComplexWanderCriminal = 912,
    TaskComplexWanderCop = 912,
    TaskComplexFollowLeaderInFormation = 913,
    TaskComplexGoToAttractor = 915,
    TaskComplexMoveAvoidOtherPedWhileWandering = 917,
    TaskComplexGoToPointAnyMeans = 918,
    TaskComplexTurnToFaceEntityOrCoord = 920,
    TaskComplexSeekEntityAnyMeans = 922,
    TaskComplexFollowLeaderAnyMeans = 923,
    TaskComplexGoToPointAiming = 924,
    TaskComplexTrackEntity = 925,
    TaskComplexFleeAnyMeans = 927,
    TaskComplexFleeShooting = 928,
    TaskComplexFollowPatrolRoute = 931,
    TaskComplexSeekEntityAiming = 933,
    TaskSimpleSlideToCoord = 934,
    TaskComplexFollowPedFootsteps = 936,
    TaskSimpleMoveTrackingEntity = 941,
    TaskComplexMoveFollowNavMeshRoute = 942,
    TaskSimpleMoveGoToPointOnRoute = 943,
    TaskComplexEscapeBlast = 944,
    TaskComplexMoveGetToPointContinuous = 945,
    TaskComplexCop = 946,
    TaskComplexSearchForPedOnFoot = 947,
    TaskComplexSearchForPedInCar = 948,
    TaskComplexMoveWander = 949,
    TaskComplexMoveBeInFormation = 950,
    TaskComplexMoveCrowdAroundLocation = 951,
    TaskComplexMoveCrossRoadAtTrafficLights = 952,
    TaskComplexMoveWaitForTraffic = 953,
    TaskComplexMoveGoToPointStandStillAchieveHeading = 955,
    TaskSimpleMoveWaitForNavMeshSpecialActionEvent = 956,
    TaskComplexMoveReturnToRoute = 958,
    TaskComplexMoveGoToShelterAndWait = 959,
    TaskComplexMoveGetOntoMainNavMesh = 960,
    TaskSimpleMoveSlideToCoord = 961,
    TaskComplexMoveGoToPointRelativeToEntityAndStandStill = 962,
    TaskComplexCopHelicopter = 963,
    TaskComplexHelicopterStrafe = 964,
    TaskComplexUseMobilePhoneAndMovement = 965,
    TaskComplexFleeAndDive = 966,
    TaskComplexGetOutOfWater = 967,
    TaskComplexSearchWander1 = 968,
    TaskComplexSearchWander2 = 969,
    TaskComplexDestroyCar = 1003,
    TaskComplexDestroyCarArmed = 1005,
    TaskSimpleBeHit = 1008,
    TaskSimpleThrowProjectile = 1018,
    TaskSimpleSetCharIgnoreWeaponRangeFlag = 1033,
    TaskComplexSeekCoverShooting = 1036,
    TaskComplexSeekCover = 1036,
    TaskComplexAimAndThrowProjectile = 1038,
    TaskSimplePlayerAimProjectile = 1039,
    TaskComplexGun = 1040,
    TaskSimpleAimGun = 1041,
    TaskSimpleFireGun = 1042,
    TaskSimpleReloadGun = 1043,
    TaskComplexSlideIntoCover = 1044,
    TaskComplexPlayerInCover = 1046,
    TaskComplexGoIntoCover = 1047,
    TaskComplexCombatClosestTargetInArea = 1048,
    TaskSimpleNewGangDriveBy = 1049,
    TaskComplexCombatAdditionalTask = 1050,
    TaskSimplePlayUpperCombatAnim = 1051,
    TaskSimplePlaySwatSignalAnim = 1052,
    TaskSimpleCombatRoll = 1053,
    TaskComplexNewUseCover = 1054,
    TaskSimplePlayAnimAndSlideIntoCover = 1055,
    TaskSimpleLoadAnimPlayAnim = 1056,
    TaskSimplePlayAnimAndSlideOutOfCover = 1057,
    TaskComplexThrowProjectile = 1058,
    TaskSimpleArrestPed = 1100,
    TaskComplexArrestPed = 1101,
    TaskSimplePlayerBeArrested = 1108,
    TaskComplexGangHasslePed = 1212,
    TaskSimpleTogglePedThreatScanner = 1301,
    TaskSimpleMoveSwim = 1304,
    TaskSimpleDuckToggle = 1306,
    TaskSimpleWaitUntilAreaCodesMatch = 1307,
    TaskComplexMoveAboutInjured = 1310,
    TaskComplexRevive = 1311,
    TaskComplexReact = 1312,
    TaskComplexUseMobilePhone = 1600,
    TaskComplexCombat = 1900,
    TaskComplexCombatFireSubtask = 1901,
    TaskComplexCombatAdvanceSubtask = 1902,
    TaskComplexCombatSeekCoverSubtask = 1903,
    TaskComplexCombatRetreatSubtask = 1904,
    TaskComplexCombatChargeSubtask = 1905,
    TaskComplexCombatInvestigateSubtask = 1906,
    TaskComplexCombatPullFromCarSubtask = 1907,
    TaskComplexCombatPersueInCarSubtask = 1908,
    TaskComplexCombatBustPed = 1910,
    TaskComplexCombatExecutePedSubtask = 1911,
    TaskComplexCombatFlankSubtask = 1913,
    TaskComplexSetAndGuardArea = 1932,
    TaskComplexStandGuard = 1933,
    TaskComplexSeperate = 1934,
    TaskSimpleNMRelax = 2104,
    TaskSimpleNMRollUpAndRelax = 2104,
    TaskSimpleNMPose = 2105,
    TaskSimpleNMBrace = 2106,
    TaskSimpleNMShot = 2107,
    TaskSimpleNMHighFall = 2108,
    TaskSimpleNMBalance = 2109,
    TaskSimpleNMExplosion = 2110,
    TaskSimpleNMOnFire = 2111,
    TaskSimpleNMScriptControl = 2112,
    TaskSimpleNMJumpRollFromRoadVehicle = 2113,
    TaskSimpleNMFlinch = 2114,
    TaskSimpleNMSit = 2115,
    TaskSimpleNMFallDown = 2116,
    TaskSimpleBlendFromNM = 2117,
    TaskComplexNM = 2118
};

export constexpr TaskID operator-(TaskID id) noexcept
{
    return static_cast<TaskID>(-std::to_underlying(id));
}

export unsigned int hashStringLowercaseFromSeed(const char* str, unsigned int seed)
{
    auto hash = seed;
    auto currentChar = str;

    if (*str == '"')
        currentChar = str + 1;

    while (*currentChar)
    {
        char character = *currentChar;

        if (*str == '"' && character == '"')
            break;

        ++currentChar;

        if ((uint8_t)(character - 'A') <= 25)
        {
            character += 32; // Convert uppercase to lowercase
        }
        else if (character == '\\')
        {
            character = '/';
        }

        hash = (1025 * (hash + character) >> 6) ^ 1025 * (hash + character);
    }

    return 32769 * (9 * hash ^ (9 * hash >> 11));
}

export class CBaseDC
{
public:
    uint32_t field_1;

public:
    static inline void* AppendAddr;
    void Append()
    {
        reinterpret_cast<void(__thiscall*)(CBaseDC*)>(AppendAddr)(this);
    }

    static inline void* operator_newAddr;
    void* operator new(std::size_t size)
    {
        return reinterpret_cast<void* (__cdecl*)(std::size_t, int32_t)>(operator_newAddr)(size, 0);
    }

    virtual ~CBaseDC() {}
    virtual void DrawCommand() {}
    virtual int32_t GetSize() { return sizeof(CBaseDC); }
};

export class T_CB_Generic_NoArgs : public CBaseDC
{
public:
    void (*cb)();

public:
    T_CB_Generic_NoArgs(void (*c)()) : CBaseDC()
    {
        cb = c;
    }

    void DrawCommand() override
    {
        cb();
    }

    int32_t GetSize() override
    {
        return sizeof(T_CB_Generic_NoArgs);
    }
};

export class CShaderFx_PushForcedTechnique : public CBaseDC
{
public:
    int32_t m_nTechId;

public:
    CShaderFx_PushForcedTechnique(int32_t techID) : CBaseDC()
    {
        m_nTechId = techID;
    }

    static inline void* DrawCommandAddr;
    void DrawCommand() override
    {
        reinterpret_cast<void (__thiscall*)(CShaderFx_PushForcedTechnique*)>(DrawCommandAddr)(this);
    }

    int32_t GetSize() override
    {
        return sizeof(T_CB_Generic_NoArgs);
    }
};

export class CShaderFx_PopForcedTechnique : public CBaseDC
{
public:
    CShaderFx_PopForcedTechnique() : CBaseDC()
    {
    }

    static inline void* DrawCommandAddr;
    void DrawCommand() override
    {
        reinterpret_cast<void (__thiscall*)(CShaderFx_PopForcedTechnique*)>(DrawCommandAddr)(this);
    }

    int32_t GetSize() override
    {
        return sizeof(T_CB_Generic_NoArgs);
    }
};

export namespace rage
{
    #define POOL_FLAG_ISFREE 0x80
    #define POOL_FLAG_REFERENCEMASK 0x7f

    class fwBasePool
    {
    public:
        uint8_t* m_aStorage;
        uint8_t* m_aFlags;
        int32_t m_nSize;
        int32_t m_nStorageSize;
        int32_t m_nFirstFreeIndex;
        int32_t m_numSlotsUsed;

    public:
        int32_t GetSize() const
        {
            return m_nSize;
        }

        int32_t GetNoOfUsedSpaces() const
        {
            return m_numSlotsUsed;
        }

        int32_t GetNoOfFreeSpaces() const
        {
            return m_nSize - m_numSlotsUsed;
        }

        int32_t GetPoolSize() const
        {
            return m_nSize;
        }

        bool GetIsFree(int32_t index) const
        {
            return (m_aFlags[index] & POOL_FLAG_ISFREE) != 0;
        }

        int GetId(int i) const
        {
            return m_aFlags[i] & POOL_FLAG_REFERENCEMASK;
        }

        uint8_t GetReference(int32_t index) const
        {
            return (m_aFlags[index] & POOL_FLAG_REFERENCEMASK);
        }

        uint8_t GetFlags(int32_t index) const
        {
            return (m_aFlags[index]);
        }

    public:
        void SetIsFree(int32_t index, bool bIsFree)
        {
            bIsFree ? (m_aFlags[index] |= POOL_FLAG_ISFREE) : (m_aFlags[index] &= ~POOL_FLAG_ISFREE);
        }

        void SetId(int i, int id)
        {
            m_aFlags[i] = (m_aFlags[i] & POOL_FLAG_ISFREE) | (id & POOL_FLAG_REFERENCEMASK);
        }

        void SetReference(int32_t index, uint8_t nReference)
        {
            m_aFlags[index] = (m_aFlags[index] & ~POOL_FLAG_REFERENCEMASK) | (((nReference & POOL_FLAG_REFERENCEMASK) > 1 ? (nReference & POOL_FLAG_REFERENCEMASK) : 1));
        }

        void MakeEmpty()
        {
            for (int32_t i = 0; i < m_nSize; i++)
            {
                SetIsFree(i, true);
                SetReference(i, 0);
            }
        }

        void Reset()
        {
            m_nFirstFreeIndex = 0;
            MakeEmpty();
        }

        void* GetAt(int32_t index)
        {
            return m_aFlags[index >> 8] == (index & 0xFF) ? &m_aStorage[(index >> 8) * m_nStorageSize] : nullptr;
        }

        int32_t GetJustIndex_NoFreeAssert(const void* entry)
        {
            int index = (((uint8_t*)entry - m_aStorage) / m_nStorageSize);
            return index;
        }

        int32_t GetIndex(const void* entry)
        {
            int i = GetJustIndex_NoFreeAssert(entry);
            return m_aFlags[i] + (i << 8);
        }

        int32_t GetJustIndex(const void* entry)
        {
            int index = GetJustIndex_NoFreeAssert(entry);
            return index;
        }

        void* GetSlot(int32_t index)
        {
            return GetIsFree(index) ? nullptr : &m_aStorage[index * m_nStorageSize];
        }

        void* New()
        {
            int32_t freeIndex = m_nFirstFreeIndex;
            int32_t* nextFree = (int32_t*)(m_aStorage + freeIndex * m_nStorageSize);
            m_nFirstFreeIndex = *nextFree;

            void* result = (void*)nextFree;
            SetIsFree(freeIndex, false);
            SetReference(freeIndex, GetReference(freeIndex) + 1);
            return result;
        }

        void* New(int32_t index)
        {
            const uint32_t i = (index >> 8);

            SetIsFree(i, false);
            SetReference(i, index & 255);

            uint8_t* pT = &m_aStorage[i * m_nStorageSize];
            int32_t* prev = &m_nFirstFreeIndex;
            while (*prev != -1 && *prev != i)
                prev = (int32_t*)(m_aStorage + *prev * m_nStorageSize);

            *prev = *(int32_t*)(m_aStorage + i * m_nStorageSize);

            m_numSlotsUsed++;
            return pT;
        }

        void Delete(void* pT)
        {
            int32_t index = GetJustIndex(pT);
            int32_t* node = (int32_t*)(m_aStorage + index * m_nStorageSize);
            *node = -1;

            if (m_nFirstFreeIndex == -1)
                m_nFirstFreeIndex = index;

            SetIsFree(index, true);

            m_numSlotsUsed--;
        }
    };

    template<class T>
    class fwPool : public fwBasePool
    {
    public:
        T* New()
        {
            return static_cast<T*>(fwBasePool::New());
        }

        T* New(int32_t index)
        {
            return static_cast<T*>(fwBasePool::New(index));
        }

        T* GetAt(int32_t index)
        {
            return static_cast<T*>(fwBasePool::GetAt(index));
        }

        T* GetSlot(int32_t index)
        {
            return static_cast<T*>(fwBasePool::GetSlot(index));
        }

        const T* GetSlot(int32_t index) const
        {
            return static_cast<const T*>(fwBasePool::GetSlot(index));
        }
    };
}

export template <typename T>
using CPool = rage::fwPool<T>;

CPool<void*>** pObjectsPool;
CPool<void*>** pTaskPool;
CPool<void*>** pPedPool;
CPool<void*>** pCamPool;
CPool<void*>** pVehiclePool;

namespace CObject
{
    export CPool<void*>* GetObjectsPool()
    {
        return *pObjectsPool;
    }
}

// Native entity-light sources shared by normal fixture submission and shadow-only cut recovery.
export namespace EntityLights
{
    bool legacy = false;
    thread_local bool gatheringShadows = false;
    thread_local uintptr_t fullStrengthSource = 0;
    uintptr_t* pModelInfos = nullptr;
    CPool<void*>** pBuildingPool = nullptr;
    CPool<void*>** pAnimatedBuildingPool = nullptr;
    CPool<void*>** pDummyPool = nullptr;
    void (__thiscall* CEntity__ProcessLightsForEntity)(void*, float) = nullptr;
    uint32_t (__thiscall* CBaseModelInfo__GetNum2dEffects)(void*) = nullptr;
    void* (__thiscall* CPool__GetAt)(void*, int32_t) = nullptr;
    void** pInteriorPool = nullptr;
    uint8_t* pFadeLodLights = nullptr;
    bool (__cdecl* CPortal__GetNoExteriorLights)() = nullptr;

    uintptr_t ModelInfo(uintptr_t entity)
    {
        auto index = *(int16_t*)(entity + 0x2E);
        return index >= 0 ? pModelInfos[index] : 0;
    }

    // CEntity::PreRender's light eligibility and alpha. The fixture fallback is exterior-only;
    // shadow recovery also needs the native interior-parent and linked-LOD handoffs.
    bool GetLightFade(uint8_t* entity, bool interiors, float& fade)
    {
        auto flags = *(uint32_t*)(entity + 0x24);
        if (!(*(uint32_t*)(entity + 0x28) & 0x10) || !(flags & 0x800000)
            || (!interiors && (flags & 0x8000000))
            || (!(flags & 0x8000000) && CPortal__GetNoExteriorLights()))
            return false;
        auto model = ModelInfo(uintptr_t(entity));
        if (!model)
            return false;
        fade = float(entity[0x63]) / 255.0f;
        auto interiorHandle = *(int32_t*)(entity + 0x48);
        if ((flags & 0x8000000) && interiorHandle != -1)
        {
            auto interior = (uint8_t*)CPool__GetAt(*pInteriorPool, interiorHandle);
            auto parent = interior ? *(uint8_t**)(interior + 0xF4) : nullptr;
            if (parent)
            {
                fade = float(parent[0x63]) / 255.0f;
                if (entity == parent)
                    fade *= *(float*)(interior + 0x10C);
                else if (entity == *(uint8_t**)(interior + 0xF8))
                    fade = float(entity[0x63]) / 255.0f;
                else
                    fade = 1.0f - *(float*)(interior + 0x10C) * fade;
            }
        }
        else if (auto lod = *(uint8_t**)(entity + 0x4C))
        {
            if ((*(uint32_t*)(lod + 0x24) & 0x800000) && *pFadeLodLights == 1
                && ((*(uint32_t*)(lod + 0x28) & 0x80000) || (*(uint16_t*)(lod + 0x5C) & 0x2000)))
                fade = std::min(fade, float(255 - lod[0x63]) / 255.0f);
        }
        fade = std::min(fade, float(*(uint32_t*)(model + 0x5C)) * 999.99994f);
        return true;
    }

    void Init()
    {
        auto preRender = hook::pattern("51 53 55 56 8B F1 0F BF 46 2E 8B 5E 28 8B 2C 85 ? ? ? ? F6 C3 10");
        legacy = preRender.empty();
        if (legacy)
            preRender = hook::pattern("83 EC 08 55 56 8B F1 0F BF 46 2E 8B 2C 85 ? ? ? ? 8B 46 28 A8 10");
        auto building = hook::pattern("6A 70 68 ? ? ? ? 68 00 7D 00 00 8B C8 E8 ? ? ? ? A3");
        auto animatedBuilding = hook::pattern("68 10 01 00 00 68 ? ? ? ? 68 F4 01 00 00 8B C8 E8 ? ? ? ? A3");
        auto dummy = hook::pattern("68 B0 36 00 00 8B C8 E8 ? ? ? ? A3");
        auto pre = preRender.get_first<uint8_t>();
        auto effectsCall = legacy ? 0x5B : 0x56;
        auto poolCall = legacy ? 0xA6 : 0xA4;
        auto lightsCall = legacy ? 0x1EE : 0x1E0;
        auto portalCall = legacy ? 0x1A3 : 0x19E;
        auto fadeLod = legacy ? 0x165 : 0x168;
        pModelInfos = *(uintptr_t**)(pre + (legacy ? 14 : 16));
        pBuildingPool = *building.get_first<CPool<void*>**>(20);
        pAnimatedBuildingPool = *animatedBuilding.get_first<CPool<void*>**>(23);
        pDummyPool = *dummy.get_first<CPool<void*>**>(13);
        CEntity__ProcessLightsForEntity = (decltype(CEntity__ProcessLightsForEntity))injector::GetBranchDestination(pre + lightsCall).as_int();
        CBaseModelInfo__GetNum2dEffects = (decltype(CBaseModelInfo__GetNum2dEffects))injector::GetBranchDestination(pre + effectsCall).as_int();
        CPool__GetAt = (decltype(CPool__GetAt))injector::GetBranchDestination(pre + poolCall).as_int();
        pInteriorPool = *(void***)(pre + (legacy ? 0xA1 : 0x9F));
        pFadeLodLights = *(uint8_t**)(pre + fadeLod + 2);
        CPortal__GetNoExteriorLights = (decltype(CPortal__GetNoExteriorLights))injector::GetBranchDestination(pre + portalCall).as_int();
    }
}

namespace CTask
{
    export CPool<void*>* GetTaskPool()
    {
        return *pTaskPool;
    }
}

namespace CPed
{
    export CPool<void*>* GetPedPool()
    {
        return *pPedPool;
    }

    export template <typename... Args, typename = std::enable_if_t<(std::is_convertible_v<Args, TaskID> && ...)>>
        bool ComparePedTasks(uintptr_t pPed, Args... args)
    {
        auto condition = [](TaskID val, TaskID param) -> bool
        {
            if (std::to_underlying(param) >= 0)
                return std::to_underlying(val) == std::to_underlying(param);
            else
                return std::to_underlying(val) != std::abs(std::to_underlying(param));
        };

        for (uintptr_t* node = *(uintptr_t**)(*(uintptr_t*)(pPed + 0x224) + 0x2E0); node != nullptr; node = reinterpret_cast<uintptr_t*>(node[3]))
        {
            TaskID value = static_cast<TaskID>(node[1]);

            if constexpr (sizeof...(args) == 0)
            {
                return false;
            }
            else
            {
                bool satisfies = true;
                ((satisfies = satisfies && condition(value, args)), ...);
                if (satisfies)
                {
                    return true;
                }
            }
        }
        return false;
    }
}

namespace CCam
{
    export CPool<void*>* GetCamPool()
    {
        return *pCamPool;
    }
}

namespace CVehicle
{
    export CPool<void*>* GetVehiclePool()
    {
        return *pVehiclePool;
    }
}

export namespace rage
{
    class Vector2
    {
    public:
        float x, y;

    public:
        Vector2() = default;
        Vector2(float x, float y) : x(x), y(y)
        {
        }

        Vector2 operator+(const Vector2& other) const
        {
            return Vector2(x + other.x, y + other.y);
        }

        Vector2 operator-(const Vector2& other) const
        {
            return Vector2(x - other.x, y - other.y);
        }

        Vector2 operator*(float scalar) const
        {
            return Vector2(x * scalar, y * scalar);
        }

        Vector2 operator/(float scalar) const
        {
            if (scalar != 0.0f)
                return Vector2(x / scalar, y / scalar);
            else
                throw std::runtime_error("Division by zero");
        }

        Vector2& operator=(const Vector2& other)
        {
            if (this != &other)
            {
                x = other.x;
                y = other.y;
            }
            return *this;
        }

        Vector2& operator+=(const Vector2& other)
        {
            x += other.x;
            y += other.y;
            return *this;
        }

        Vector2& operator+=(float scalar)
        {
            x += scalar;
            y += scalar;
            return *this;
        }

        Vector2& operator-=(const Vector2& other)
        {
            x -= other.x;
            y -= other.y;
            return *this;
        }

        Vector2& operator*=(const Vector2& other)
        {
            x *= other.x;
            y *= other.y;
            return *this;
        }

        bool operator==(const Vector2& other) const
        {
            return x == other.x && y == other.y;
        }

        bool operator!=(const Vector2& other) const
        {
            return !(*this == other);
        }

        float Heading() const
        {
            return atan2f(-x, y);
        }

        float Magnitude()
        {
            return sqrt(x * x + y * y);
        }

        void Translate(float x, float y, float z)
        {
            this->x += x;
            this->y += y;
        }

        void Normalize()
        {
            float mag = Magnitude();
            if (mag > 0.0f)
            {
                x /= mag;
                y /= mag;
            }
            else
            {
                x = 0.0f;
                y = 0.0f;
            }
        }
    };

    class Vector3
    {
    public:
        float x, y, z;

    public:
        Vector3() = default;
        Vector3(float x, float y, float z) : x(x), y(y), z(z)
        {
        }

        Vector3 operator+(const Vector3& other) const
        {
            return Vector3(x + other.x, y + other.y, z + other.z);
        }

        Vector3 operator-(const Vector3& other) const
        {
            return Vector3(x - other.x, y - other.y, z - other.z);
        }

        Vector3 operator*(float scalar) const
        {
            return Vector3(x * scalar, y * scalar, z * scalar);
        }

        Vector3 operator/(float scalar) const
        {
            if (scalar != 0.0f)
                return Vector3(x / scalar, y / scalar, z / scalar);
            else
                throw std::runtime_error("Division by zero");
        }

        Vector3& operator=(const Vector3& other)
        {
            if (this != &other)
            {
                x = other.x;
                y = other.y;
                z = other.z;
            }
            return *this;
        }

        Vector3& operator+=(const Vector3& other)
        {
            x += other.x;
            y += other.y;
            z += other.z;
            return *this;
        }

        Vector3& operator+=(float scalar)
        {
            x += scalar;
            y += scalar;
            z += scalar;
            return *this;
        }

        Vector3& operator-=(const Vector3& other)
        {
            x -= other.x;
            y -= other.y;
            z -= other.z;
            return *this;
        }

        Vector3& operator*=(const Vector3& other)
        {
            x *= other.x;
            y *= other.y;
            z *= other.z;
            return *this;
        }

        bool operator==(const Vector3& other) const
        {
            return x == other.x && y == other.y && z == other.z;
        }

        bool operator!=(const Vector3& other) const
        {
            return !(*this == other);
        }

        float Heading() const
        {
            return atan2f(-x, y);
        }

        float Magnitude()
        {
            return sqrt(x * x + y * y + z * z);
        }

        void Translate(float x, float y, float z)
        {
            this->x += x;
            this->y += y;
            this->z += z;
        }

        void Normalize()
        {
            float mag = Magnitude();
            if (mag > 0.0f)
            {
                x /= mag;
                y /= mag;
                z /= mag;
            }
            else
            {
                x = 0.0f;
                y = 0.0f;
                z = 0.0f;
            }
        }
    };

    class Vector4
    {
    public:
        float x, y, z, w;

    public:
        Vector4() = default;
        Vector4(float x, float y, float z, float w) : x(x), y(y), z(z), w(w)
        {
        }
        Vector4(const Vector3& other) : x(other.x), y(other.y), z(other.z), w(0.0f)
        {
        }

        operator Vector3() const
        {
            return Vector3(x, y, z);
        }

        Vector4 operator+(const Vector4& other) const
        {
            return Vector4(x + other.x, y + other.y, z + other.z, w + other.w);
        }

        Vector4 operator-(const Vector4& other) const
        {
            return Vector4(x - other.x, y - other.y, z - other.z, w - other.w);
        }

        Vector4 operator*(float scalar) const
        {
            return Vector4(x * scalar, y * scalar, z * scalar, w * scalar);
        }

        Vector4 operator+(float scalar) const
        {
            return Vector4(x + scalar, y + scalar, z + scalar, w + scalar);
        }

        Vector4 operator-(float scalar) const
        {
            return Vector4(x - scalar, y - scalar, z - scalar, w - scalar);
        }

        friend Vector4 operator*(float scalar, const Vector4& vec)
        {
            Vector4 result;

            result.x = vec.x * scalar;
            result.y = vec.y * scalar;
            result.z = vec.z * scalar;
            result.w = vec.w * scalar;

            return result;
        }

        Vector4 operator/(float scalar) const
        {
            if (scalar != 0.0f)
                return Vector4(x / scalar, y / scalar, z / scalar, w / scalar);
            else
                throw std::runtime_error("Division by zero");
        }

        Vector4& operator=(const Vector4& other)
        {
            if (this != &other)
            {
                x = other.x;
                y = other.y;
                z = other.z;
                w = other.w;
            }
            return *this;
        }

        Vector4& operator+=(const Vector4& other)
        {
            x += other.x;
            y += other.y;
            z += other.z;
            w += other.w;
            return *this;
        }

        Vector4& operator-=(const Vector4& other)
        {
            x -= other.x;
            y -= other.y;
            z -= other.z;
            w -= other.w;
            return *this;
        }

        bool operator==(const Vector4& other) const
        {
            return x == other.x && y == other.y && z == other.z && w == other.w;
        }

        bool operator!=(const Vector4& other) const
        {
            return !(*this == other);
        }

        float Heading() const
        {
            return atan2f(-x, y);
        }

        float Magnitude()
        {
            return sqrt(x * x + y * y + z * z + w * w);
        }

        void Translate(float x, float y, float z, float w)
        {
            this->x += x;
            this->y += y;
            this->z += z;
            this->w += w;
        }

        void Translate(float x, float y)
        {
            this->x += x;
            this->y += y;
            this->z += x;
            this->w += y;
        }
    };

    Vector3 operator+(const Vector3& v3, const Vector4& v4)
    {
        return Vector3(v3.x + v4.x, v3.y + v4.y, v3.z + v4.z);
    }

    Vector3 operator+(const Vector4& v4, const Vector3& v3)
    {
        return Vector3(v4.x + v3.x, v4.y + v3.y, v4.z + v3.z);
    }

    class Matrix44
    {
    public:
        Vector4 right;
        Vector4 up;
        Vector4 at;
        Vector4 pos;
    };

    enum grcTextureFormat : uint8_t
    {
        GRCFMT_UNKNOWN,
        GRCFMT_R5G6B5,
        GRCFMT_A8R8G8B8,
        GRCFMT_R16F,
        GRCFMT_R32F,
        GRCFMT_A2R10G10B10,
        GRCFMT_A16B16G16R16F,
        GRCFMT_G16R16,
        GRCFMT_G16R16F,
        GRCFMT_A32B32G32R32F,
        GRCFMT_A16B16G16R16F2,
        GRCFMT_A16B16G16R16,
        GRCFMT_L8,
        GRCFMT_D24S8 = 0xE,
        GRCFMT_X8R8G8B8 = 0x10,
        GRCFMT_NULL = 0x11,
    };

    inline std::vector<std::pair<grcTextureFormat, D3DFORMAT>> m_Formats
    {
        { GRCFMT_UNKNOWN,        D3DFMT_UNKNOWN },
        { GRCFMT_R5G6B5,         D3DFMT_R5G6B5 },
        { GRCFMT_A8R8G8B8,       D3DFMT_A8R8G8B8 },
        { GRCFMT_R16F,           D3DFMT_R16F },
        { GRCFMT_R32F,           D3DFMT_R32F },
        { GRCFMT_A2R10G10B10,    D3DFMT_A2R10G10B10 },
        { GRCFMT_A16B16G16R16F,  D3DFMT_A16B16G16R16F },
        { GRCFMT_G16R16,         D3DFMT_G16R16 },
        { GRCFMT_G16R16F,        D3DFMT_G16R16F },
        { GRCFMT_A32B32G32R32F,  D3DFMT_A32B32G32R32F },
        { GRCFMT_A16B16G16R16F2, D3DFMT_A16B16G16R16F },
        { GRCFMT_A16B16G16R16,   D3DFMT_A16B16G16R16 },
        { GRCFMT_L8,             D3DFMT_L8 },
        { GRCFMT_D24S8,          D3DFMT_D24S8 },
        { GRCFMT_X8R8G8B8,       D3DFMT_X8R8G8B8 },
    };

    inline grcTextureFormat getEngineTextureFormat(D3DFORMAT format)
    {
        for (auto& pair : m_Formats)
        {
            if (pair.second == format)
                return pair.first;
        }
        return GRCFMT_UNKNOWN;
    }

    inline D3DFORMAT getD3DTextureFormat(grcTextureFormat format)
    {
        for (auto& pair : m_Formats)
        {
            if (pair.first == format)
                return pair.second;
        }
        return D3DFMT_UNKNOWN;
    }

    struct grcViewportWindow
    {
        float X;
        float Y;
        float Width;
        float Height;
        float MinZ;
        float MaxZ;
    };

    class grcViewport
    {
    public:
        float mWorldMatrix44[4][4];
        float mCameraMatrix[4][4];
        float mWorldMatrix[4][4];
        float mWorldViewMatrix[4][4];
        float mWorldViewProjMatrix[4][4];
        float mViewInverseMatrix[4][4];
        float mViewMatrix[4][4];
        float mProjectionMatrix[4][4];
        float mMatrix_200[4][4];//FrustumLRTB?
        float mMatrix_240[4][4];//FrustumNFNF?
        grcViewportWindow mGrcViewportWindow1;
        grcViewportWindow mGrcViewportWindow2;//UnclippedWindow?
        int mWidth;
        int mHeight;
        float mFov;
        float mAspect;
        float mNearClip;
        float mFarClip;
        float field_2C8;
        float field_2CC;
        float mScaleX;
        float mScaleY;
        float field_2D8;
        float field_2DC;
        Vector4 field_2E0;
        bool mIsPerspective;
        char gap_2f1[3];
        int field_2F4;
        int field_2F8;
        int field_2FC;
        Vector4 mFrustumClipPlanes[6];
        int field_360;
        int field_364;
        int field_368;
        int field_36C;
        int field_370;
        int field_374;
        int field_378;
        int field_37C;
        int field_380;
        int field_384;
        int field_388;
        int field_38C;
        int field_390;
        int field_394;
        int field_398;
        int field_39C;
        int field_3A0;
        int field_3A4;
        int field_3A8;
        int field_3AC;
        int field_3B0;
        int field_3B4;
        int field_3B8;
        int field_3BC;
        int field_3C0;
        int field_3C4;
        int field_3C8;
        int field_3CC;
        int field_3D0;
        int field_3D4;
        int field_3D8;
        int field_3DC;
        bool mInvertZInProjectionMatrix;
        char field_3E1[3];
        int field_3E4;
        int field_3E8;
        int field_3EC;
    };

    grcViewport** pCurrentViewport = nullptr;
    grcViewport* GetCurrentViewport()
    {
        return *pCurrentViewport;
    }

    VALIDATE_SIZE(grcViewport, 0x3F0);

    struct grcImage
    {
        uint16_t mWidth;
        uint16_t mHeight;
        int32_t mFormat;
        int32_t mType;
        uint16_t mStride;
        uint16_t mDepth;
        void* mPixelData;
        int32_t* field_14;
        grcImage* mNextLevel;
        grcImage* mNextSlice;
        uint32_t mRefCount;
        uint8_t gap24[8];
        int field_2C;
        float field_30[3];
        int32_t field_3C;
        float field_40[3];
        int field_4C;
    };

    VALIDATE_SIZE(grcImage, 0x50);

    class datBase
    {
    protected:
        uint32_t* _vft;
    };

    class pgBase : public datBase
    {
        uint32_t mBlockMap;
    };

    VALIDATE_SIZE(pgBase, 0x8);

    class grcRenderTargetPC;
    struct grcRenderTargetDesc
    {
        grcRenderTargetDesc()
            : field_0(0)
            , mMultisampleCount(0)
            , field_8(1)
            , mLevels(1)
            , field_10(1)
            , field_11(1)
            , field_1C(1)
            , field_24(1)
            , field_26(1)
            , field_28(1)
            , field_12(0)
            , mDepthRT(0)
            , field_18(0)
            , field_20(0)
            , field_25(0)
            , field_27(0)
            , field_29(0)
            , field_2A(0)
            , mFormat(GRCFMT_UNKNOWN)
        {
        }

        char field_0;
        int mMultisampleCount;
        char field_8;
        int mLevels;
        char field_10;
        char field_11;
        char field_12;
        grcRenderTargetPC* mDepthRT;
        char field_18;
        int field_1C;
        int field_20;
        bool field_24;
        char field_25;
        char field_26;
        char field_27;
        char field_28;
        char field_29;
        char field_2A;
        alignas(4) grcTextureFormat mFormat;
    };

    class grcRenderTarget : public pgBase
    {
    public:
        uint8_t field_8;
        uint8_t field_9;
        int16_t field_A;
        int32_t field_C;
        int32_t field_10;
        uint32_t mType;
        int32_t* field_18;
        int16_t field_1C;
        int16_t field_1E;
        int32_t field_20;
        int16_t field_24;
        int16_t field_26;
        int32_t field_28;
        uint16_t field_2C;
        uint16_t field_2E;
    };

    VALIDATE_SIZE(grcRenderTargetDesc, 0x30);

    class grcRenderTargetPC : public  grcRenderTarget
    {
    public:
        char* mName;
        IDirect3DTexture9* mD3DTexture;
        IDirect3DSurface9* mD3DSurface;
        uint16_t mWidth;
        uint16_t mHeight;
        grcTextureFormat mFormat;
        uint8_t mIndex;
        uint8_t mBitsPerPixel;
        uint8_t mMultisampleCount;
        bool field_44;
        uint8_t gap45[2];
        uint8_t field_47;
        uint32_t mLevels;
        bool field_4C;
        bool field_4D;
        uint8_t field_4E;

        void Destroy(uint8_t a2 = 1)
        {
            auto func = (void(__thiscall*)(grcRenderTargetPC*, uint8_t))(_vft[0]);
            func(this, a2);
        }
    };

    VALIDATE_SIZE(grcRenderTargetPC, 0x50);

    class grcTexturePC : pgBase
    {
    public:
        uint8_t field_8;
        uint8_t mDepth;
        uint16_t mRefCount;
        int32_t field_C;
        int32_t field_10;
        char* mName;
        IDirect3DTexture9* mD3DTexture;
        uint16_t mWidth;
        uint16_t mHeight;
        int32_t mFormat;
        uint16_t mStride;
        uint8_t mTextureType;
        uint8_t mMipCount;
        D3DVECTOR field_28;
        D3DVECTOR field_34;
        grcTexturePC* mPrevious;
        grcTexturePC* mNext;
        void* mPixelData;
        uint8_t field_4C;
        uint8_t field_4D;
        uint8_t field_4E;
        uint8_t field_4F;

        bool Init()
        {
            auto func = (grcTexturePC * (__thiscall*)(grcTexturePC*))(_vft[4]);
            return func(this);
        }
    };

    VALIDATE_SIZE(grcTexturePC, 0x50);

    struct grcTextureReferenceBase : public pgBase
    {
        char field_8;
        char field_9;
        int16_t m_wUsageCount;
        int field_C;
    };

    struct grcTextureReference : public grcTextureReferenceBase
    {
        int field_10;
        const char* m_pszName;
        grcTexturePC* m_pTexture;
    };

    namespace grcDevice
    {
        struct grcResolveFlags
        {
            grcResolveFlags()
                : Depth(1.0f)
                , BlurKernelSize(1.0f)
                , Color(0)
                , Stencil(0)
                , ColorExpBias(0)
                , ClearColor(false)
                , ClearDepthStencil(false)
                , BlurResult(false)
                , NeedResolve(true)
                , MipMap(true)
            {
            }

            float Depth;
            float BlurKernelSize;
            uint32_t Color;
            uint32_t Stencil;
            int ColorExpBias;
            bool ClearColor;
            bool ClearDepthStencil;
            bool BlurResult;
            bool NeedResolve;
            bool MipMap;
        };

        IDirect3DDevice9** ms_pD3DDevice = nullptr;
        int32_t* ms_nActiveWidth = nullptr;
        int32_t* ms_nActiveHeight = nullptr;
        bool* ms_bNoBlockOnLostFocus = nullptr;

        IDirect3DDevice9* GetD3DDevice()
        {
            return *ms_pD3DDevice;
        }

        void* SetCallbackAddr;
        class FunctorBase
        {
        public:
            FunctorBase()
            {
                memset(mMemFunc, 0xAA, 8);
                mCallee = 0;
            }

            FunctorBase(void* callee, void(__fastcall* function)(), void* mf, uint32_t size)
            {
                auto SetCallback = (void(__thiscall*)(FunctorBase*, void*, void(__fastcall*)(), void*, uint32_t))SetCallbackAddr;
                SetCallback(this, callee, function, mf, size);
            }

            union
            {
                void(__fastcall* mFunction)();
                uint8_t mMemFunc[8];
            };

            uint32_t mCallee;
        };

        class Functor0 : public FunctorBase
        {
        public:
            Functor0(void* callee, void(__fastcall* function)(), void* mf, uint32_t size)
                : FunctorBase(callee, function, mf, size)
            {
                mThunk = Translator;
            }

        private:
            void(__cdecl* mThunk)(FunctorBase*);

            static void Translator(FunctorBase* functor)
            {
                functor->mFunction();
            }
        };

        VALIDATE_SIZE(Functor0, 0x10);

        void(__cdecl* RegisterDeviceCallbacks)(Functor0 onLost, Functor0 onReset);
    }

    class grcTextureFactoryPC;
    class grcTextureFactory
    {
    protected:
        uint32_t* _vft;

    public:
        bool field_4;
        char _gap5[3];

        static inline grcTextureFactoryPC** g_pTextureFactory = nullptr;
        static grcTextureFactoryPC* GetInstance()
        {
            return *g_pTextureFactory;
        }
    };

    class grcTextureFactoryPC : public grcTextureFactory
    {
    public:
        IDirect3DSurface9* mPrevRenderTargets[3];
        int32_t field_14;
        int32_t field_18;
        int32_t field_1C;
        int32_t field_20;
        int32_t field_24;
        IDirect3DSurface9* mD3D9Surfaces[4];
        uint8_t gap38[4];
        int32_t field_3C;
        int32_t field_40;
        int32_t field_44;
        IDirect3DSurface9* field_48;
        IDirect3DSurface9* mDepthStencilSurface;
        IDirect3DSurface9* field_50;
        grcRenderTargetPC* field_54;
        int32_t field_58;
        int32_t field_5C;
        int32_t field_60;
        int32_t field_64;
        int32_t field_68;
        int32_t field_6C;
        int32_t field_70;

        //virtuals
        grcTexturePC* Create(grcImage* image, void* arg2)
        {
            auto func = (grcTexturePC * (__stdcall*)(grcImage*, void*))(_vft[2]);
            return func(image, arg2);
        }

        grcRenderTargetPC* __stdcall CreateRenderTarget(const char* name, int32_t a2, uint32_t width, uint32_t height, uint32_t bitsPerPixel, grcRenderTargetDesc* desc)
        {
            auto func = (grcRenderTargetPC * (__stdcall*)(const char*, int32_t, uint32_t, uint32_t, uint32_t, grcRenderTargetDesc*))(_vft[14]);
            return func(name, a2, width, height, bitsPerPixel, desc);
        }

        void LockRenderTarget(uint32_t index, grcRenderTargetPC* color, grcRenderTargetPC* depth, uint32_t a5 = 0, bool a6 = 1, uint32_t mip = 0)
        {
            auto func = (void(__thiscall*)(grcTextureFactory*, uint32_t, grcRenderTargetPC*, grcRenderTargetPC*, uint32_t, bool, uint32_t))(_vft[15]);
            func(this, index, color, depth, a5, a6, mip);
        }

        void UnlockRenderTarget(uint32_t index, grcDevice::grcResolveFlags* resolveFlags, int32_t unused = -1)
        {
            auto func = (void(__thiscall*)(grcTextureFactory*, uint32_t, grcDevice::grcResolveFlags*, int32_t))(_vft[16]);
            func(this, index, resolveFlags, unused);
        }

        static inline std::unordered_map<std::string, grcTexturePC*> TextureCache;

    private:
        // The game and the render thread can register render targets concurrently during startup.
        static inline std::mutex RTCacheMutex;
        static inline std::unordered_map<std::string, grcRenderTargetPC*> RTCache;

    public:
        static inline SafetyHookInline shCreateTexture{};
        static grcTexturePC* __fastcall CreateTexture(grcTextureFactoryPC* _this, void* edx, const char* name, void* a3)
        {
            auto ret = shCreateTexture.fastcall<grcTexturePC*>(_this, edx, name, a3);
            TextureCache[name] = ret;
            return ret;
        }

        static inline SafetyHookInline shCreateRT{};
        static grcRenderTargetPC* __stdcall CreateRT(const char* name, int32_t a2, uint32_t width, uint32_t height, uint32_t bitsPerPixel, grcRenderTargetDesc* desc)
        {
            // Scale phone screen/phone camera rendertarget resolution with game resolution.
            if (std::string_view(name) == "PHONE_SCREEN" || std::string_view(name) == "PHOTO" || std::string_view(name) == "FullScreenCopy2")
            {
                auto res = (int32_t)(std::ceil((float)*rage::grcDevice::ms_nActiveHeight / 720.0f) * 256.0f);
                width = res;
                height = res;
            }
            else if (std::string_view(name) == "WATER_SURFACE0_COLOUR" || std::string_view(name) == "WATER_SURFACE1_COLOUR")
            {
                // Force water surface rendertarget resolution to always be 256x256. This matches the water tiling on the console version.
                width = 256;
                height = 256;
            }
            else if (std::string_view(name) == "MIRROR_RT" || std::string_view(name) == "MIRROR_DT")
            {
                // Adjust mirror rendertarget dimensions (PS3 dimensions)
                height /= 2;
            }
            else if (std::string_view(name) == "WATER_REFLECTION_COLOUR" || std::string_view(name) == "WATER_REFLECTION_DEPTH")
            {
                // Adjust water reflection rendertarget dimensions (PS3 dimensions)
                width = (width * 5) / 4;
                height /= 2;
            }

            else if (std::string_view(name) == "_STENCIL_BUFFER_" && desc)
            {
                // The fourth G-buffer target: the stencil stays in r, the motion vectors of temporal AA go to g and b
                desc->mFormat = GRCFMT_A16B16G16R16F;
                bitsPerPixel = 64;
            }

            auto ret = shCreateRT.stdcall<grcRenderTargetPC*>(name, a2, width, height, bitsPerPixel, desc);

            std::lock_guard lock(RTCacheMutex);
            RTCache[name] = ret;
            return ret;
        }

        static grcTexturePC* GetTextureByName(const char* name)
        {
            if (TextureCache.contains(name))
                return TextureCache[name];
            return nullptr;
        }

        static grcRenderTargetPC* GetRTByName(const char* name)
        {
            std::lock_guard lock(RTCacheMutex);
            if (auto it = RTCache.find(name); it != RTCache.end())
                return it->second;
            return nullptr;
        }

        static void RemoveRTByName(const char* name)
        {
            std::lock_guard lock(RTCacheMutex);
            RTCache.erase(name);
        }

        static grcTexturePC* FindTextureByRawPointer(IDirect3DTexture9* ptr)
        {
            for (auto& [name, tex] : TextureCache)
            {
                if (tex->mD3DTexture == ptr)
                    return tex;
            }
            return nullptr;
        }

        static grcRenderTargetPC* FindRTByRawPointer(IDirect3DTexture9* ptr)
        {
            std::lock_guard lock(RTCacheMutex);
            for (auto& [name, rt] : RTCache)
            {
                if (rt->mD3DTexture == ptr)
                    return rt;
            }
            return nullptr;
        }
    };

    VALIDATE_SIZE(grcTextureFactoryPC, 0x74);

    enum eLightType
    {
        LT_POINT = 0x0,
        LT_DIR = 0x1,
        LT_SPOT = 0x2,
        LT_AMBOCC = 0x3,
        LT_CLAMPED = 0x4,
    };

    enum eLightFlags
    {
        LIGHTFLAG_CAST_STATIC_GEOM_SHADOWS = (1 << 1),
        LIGHTFLAG_CAST_DYNAMIC_GEOM_SHADOWS = (1 << 2),
        LIGHTFLAG_DRAW_VOLUME = (1 << 3),
        LIGHTFLAG_NO_SPECULAR = (1 << 4),
        LIGHTFLAG_CUTSCENE = (1 << 7),
        LIGHTFLAG_VEHICLE = (1 << 8),
        LIGHTFLAG_TRAFFIC_LIGHT = (1 << 9),
        LIGHTFLAG_USE_VEHICLE_TWIN = (1 << 10), // PC only, set on the player's headlights
    };

    class CLightSource
    {
    public:
        Vector3 mDirection;
        float field_C;
        Vector3 mTangent;
        float field_1C;
        Vector3 mPosition;
        float field_2C;
        Vector4 mColor;
        float mIntensity;
        eLightType mType;
        uint32_t mFlags;
        int32_t mCoronaTexHash;
        int32_t mProjTexHash;
        float mRadius;
        float mInnerConeAngle;
        float mOuterConeAngle;
        int32_t mShadowTrackingID;
        int32_t mShadowCacheIndex;
        int32_t mInteriorIndex;
        int32_t mRoomIndex;
        float mVolumeIntensity;
        float mVolumeScale;
        int8_t field_78[7];
        char field_7F;
    };

    VALIDATE_SIZE(CLightSource, 0x80);

    namespace scrEngine
    {
        uint32_t* ms_dwNativeTableSize;
        uint32_t** ms_pNatives;
    }

    namespace scrProgram
    {
        uintptr_t** ms_pGlobals;
        uint32_t* ms_pGlobalsSize;
    }

    namespace grcWindow
    {
        int32_t* ms_nActiveWidth;
        int32_t* ms_nActiveHeight;
        int32_t* ms_nActiveRefreshrate;

        bool* ms_bWindowed;
        bool* ms_bOnTop;
        bool* ms_bFocusLost;
    }

    struct grmShaderInfo_Parameter
    {
        char nbType;
        char nbCount;
        char nbValueLength;
        char nbAnnotationsCount;
        const char* pszName;
        const char* pszDescription;
        int dwNameHash;
        int dwDescriptionHash;
        int pAnnotations;
        void* pValue;
        int16_t m_wVertexFragmentRegister;
        int16_t m_wPixelFragmentRegister;
        int pdwParameterHashes;
        int field_24;
        int field_28;
        int field_2C;
    };

    VALIDATE_SIZE(grmShaderInfo_Parameter, 0x30);

    #pragma pack(push, 1)
    struct sysArray
    {
        int pData;
        int16_t wCount;
        int16_t wSize;
    };
    #pragma pack(pop)

    struct grmShaderInfo_Values
    {
        int ppValues;
        int pOwner;
        int dwSize;
        int dwTotalDataSize;
        int pnbArraySizes;
        int dwEffectHash;
        int field_18;
        int field_1C;
        int field_20;
    };

    class grmShaderInfo
    {
        sysArray m_techniques;
        sysArray m_parameters;
        sysArray m_vsFragments;
        sysArray m_psFragments;
        const char* m_pszShaderPath;
        int m_dwEffectHash;
        int m_dwFileTimeLow;
        int m_dwFileTimeHigh;
        grmShaderInfo_Values m_values;
        int m_pNext;

    public:
        static inline std::vector<std::pair<std::string, std::pair<std::string, int>>> ShaderParamNames;
        static inline std::vector<std::array<float, 4>> ShaderParamData;

        static inline size_t registerShaderParam(const char* shader, const char* param)
        {
            ShaderParamNames.emplace_back(shader, std::make_pair(param, -1));
            ShaderParamData.emplace_back(); // zero-initialized
            return ShaderParamNames.size() - 1;
        }

        static inline void setShaderParamData(size_t idx, const void* src, size_t size)
        {
            std::memcpy(ShaderParamData[idx].data(), src, std::min(size, sizeof(decltype(ShaderParamData)::value_type)));
        }

        static inline decltype(ShaderParamData)::value_type& getShaderParamData(size_t idx)
        {
            return ShaderParamData[idx];
        }

        static inline int(__cdecl* getGlobalParameterIndexByName)(const char* a1) = nullptr;
        static inline int(__fastcall* getParamIndex)(grmShaderInfo* instance, void* edx, const char* name, int a3) = nullptr;

        static inline SafetyHookInline shsub_436D70{};
        static void __fastcall setShaderParam(grmShaderInfo* _this, void* edx, void* a2, int index, void* pDataArr, int nArrSize, int a6, int a7)
        {
            if (_this->m_parameters.wCount)
            {
                auto sv = std::string_view(_this->m_pszShaderPath);
                auto last_slash = sv.find_last_of('/');
                auto shader_name = last_slash != std::string_view::npos ? sv.substr(last_slash + 1) : sv;

                auto it = std::find_if(ShaderParamNames.begin(), ShaderParamNames.end(), [&](auto& pair)
                {
                    int& cachedIdx = pair.second.second;
                    if (cachedIdx <= 0) cachedIdx = getParamIndex(_this, edx, pair.second.first.c_str(), 1);
                    return index == cachedIdx && shader_name == pair.first;
                });

                if (it != ShaderParamNames.end())
                {
                    size_t idx = std::distance(ShaderParamNames.begin(), it);
                    setShaderParamData(idx, pDataArr, nArrSize);
                }
            }
            shsub_436D70.unsafe_fastcall(_this, edx, a2, index, pDataArr, nArrSize, a6, a7);
        }

        static void __fastcall setShaderParamOriginal(grmShaderInfo* _this, void* edx, void* a2, int index, void* pDataArr, int nArrSize, int a6, int a7)
        {
            shsub_436D70.unsafe_fastcall(_this, edx, a2, index, pDataArr, nArrSize, a6, a7);
        }
    };

    namespace Matrix34
    {
        void (__fastcall* FromEulersXYZ)(float* _this, void* edx, float* a2) = nullptr;
    };

    namespace grmShaderFx
    {
        int32_t (__cdecl* RegisterTechniqueGroup)(const char*) = nullptr;
    }
}

export namespace rage
{
    enum scrThreadId : int32_t
    {
        THREAD_INVALID = 0x0,
    };

    enum scrProgramId : uint32_t
    {
        srcpidNONE = 0x0,
    };

    union scrValue
    {
        int Int;
        float Float;
        bool Bool;
        void* Reference;
        const char* String;
    };

    class scrThread
    {
    public:
        enum State
        {
            RUNNING,
            BLOCKED,
            ABORTED,
            HALTED
        };

        struct Serialized
        {
            scrThreadId m_ThreadId;
            scrProgramId m_Prog;
            State m_State;
            int m_PC;
            int m_FP;
            int m_SP;
            float m_TimerA;
            float m_TimerB;
            float m_Wait;
            int m_MinPC;
            int m_MaxPC;
            uint8_t pad[42];
        };

        struct Info
        {
            scrValue* ResultPtr;
            int32_t ParamCount;
            scrValue* Params;
            int32_t BufferCount;
            Vector3* Orig[4];
            Vector4 Buffer[4];

            Info() = default;
            Info(scrValue* resultPtr, int32_t parameterCount, scrValue* params) :
                ResultPtr(resultPtr), ParamCount(parameterCount), Params(params),
                BufferCount(0)
            {
            }
        };

        struct InfoWithBuf : Info
        {
            uint8_t Buf[64] = {};

            inline InfoWithBuf()
            {
                Params = (rage::scrValue*)&Buf;
                ResultPtr = (rage::scrValue*)&Buf;
                ParamCount = 0;
                BufferCount = 0;
            }

            template <typename T>
            void Fill(T value)
            {
                *reinterpret_cast<T*>(Buf + 4 * ParamCount) = value;
                ParamCount++;
            }
        };

        int32_t vt;
        Serialized m_Serialized;
        int32_t* m_Stack;
        int32_t* m_iInstructionCount;
        int32_t* m_argStructSize;
        int32_t* m_argStructOffset;
        const char* m_AbortReason;
        char m_szProgramName[24];
        int m_dwSavedDeathArrestIP;
        int m_dwSavedDeatharrestFrameSP;
        int m_dwSavedDeatharrestStackOff;
        char m_bOnMission;
        bool m_bSafeForNetworkGame;
        bool m_bThisScriptShouldBeSaved;
        bool m_bPlayerControlOnInMissionCleanup;
        bool m_bClearHelpInMissionCleanup;
        bool m_bMiniGameScript;
        bool m_bAllowNonMinigameTextMessages;
        bool m_bAllowOneTimeOnlyCommandToRun;
        bool m_bPaused;
        bool m_bCanBePaused;
        bool m_eHandleType;                   //handle type 0: ped, 1: object, 2: world point
        bool field_9F;
        int m_handle;
        bool m_bCanRemoveBlipsCreatedByAnyScript;
        int field_A8;
        int m_dwFlags;                        //0x1 = player may enter only specified vehicle

    public:
        static inline sysArray* sm_Threads;
        static inline scrThread** s_CurrentThread;

    public:
        static inline scrThread* (*GetActiveThread)();
        static inline scrThread* (*GetThread)(scrThreadId id);
        static inline void (*RegisterCommand)(uint32_t hashCode, void (*handler)());

        static inline SafetyHookInline shGetActiveThread{};
        static inline void* GetActiveThreadHook()
        {
            auto ret = shGetActiveThread.unsafe_call<void*>();

            if (!ret)
            {
                static rage::scrThread dummyThread;
                memset(&dummyThread, 0, sizeof(rage::scrThread));
                return static_cast<void*>(&dummyThread);
            }

            return ret;
        }
    };
}

export namespace CViewport3DScene
{
    rage::grcRenderTargetPC** pGBufferRTs = nullptr;
    rage::grcRenderTargetPC** pStencilRT = nullptr;

    rage::grcRenderTargetPC* GetDiffuseRT()
    {
        return pGBufferRTs[0];
    }

    rage::grcRenderTargetPC* GetNormalRT()
    {
        return pGBufferRTs[1];
    }

    rage::grcRenderTargetPC* GetSpecularAoRT()
    {
        return pGBufferRTs[2];
    }

    rage::grcRenderTargetPC* GetDepthRT()
    {
        return pGBufferRTs[3];
    }

    rage::grcRenderTargetPC* GetStencilRT()
    {
        return *pStencilRT;
    }
}

export namespace CMenuManager
{
    bool* m_MenuActive = nullptr;
    uint8_t* bLoadscreenShown = nullptr;
}

export namespace CMenu
{
    int* m_pMenuID = nullptr;
    int(__cdecl* m_pGetSelectedItem)(int menuID) = nullptr;

    int getSelectedItem()
    {
        return CMenu::m_pGetSelectedItem(*m_pMenuID);
    }
}

export namespace CCamera
{
    bool(*isWidescreenBordersActive)();
}

export namespace TimeCycle
{
    void (__cdecl* Initialise)() = nullptr;
    void (__cdecl* InitialiseModifiers)() = nullptr;
    float* m_InteriorBlendStrength = nullptr;
}

export namespace CWeather
{
    enum eWeatherType : uint32_t
    {
        EXTRASUNNY,
        SUNNY,
        SUNNY_WINDY,
        CLOUDY,
        RAIN,
        DRIZZLE,
        FOGGY,
        LIGHTNING
    };

    float* Rain = nullptr;
    eWeatherType* OldWeatherType = nullptr;
    eWeatherType* NewWeatherType = nullptr;
    float* InterpolationValue = nullptr;

    eWeatherType GetOldWeatherType()
    {
        return *OldWeatherType;
    }

    eWeatherType GetNewWeatherType()
    {
        return *NewWeatherType;
    }

    float GetWeatherInterpolationValue()
    {
        return *InterpolationValue;
    }
}

export namespace CClock
{
    uint8_t* ms_nGameClockHours;
    uint8_t* ms_nGameClockMinutes;
    uint16_t* ms_nGameClockSeconds;

    uint8_t GetHours() { return *ms_nGameClockHours; }
    uint8_t GetMinutes() { return *ms_nGameClockMinutes; }
    int16_t GetSeconds() { return *ms_nGameClockSeconds; }
}

export namespace CPlayer
{
    uintptr_t (*getLocalPlayerPed)() = nullptr;
    uintptr_t (*findPlayerCar)() = nullptr;
}

export namespace CPlayerPed
{
    uintptr_t (__thiscall* GetControlFromPlayer)(uintptr_t playerPed) = nullptr;
}

export namespace CTaskManager
{
    uintptr_t (__thiscall* FindActiveTaskByType)(uintptr_t taskManager, int type) = nullptr;
}

export enum class eRagdollTriggerTypes : uint32_t
{
    RAGDOLL_TRIGGER_SCRIPT = 0x12,
};

export namespace CTaskSimpleNM
{
    bool (__cdecl* CanUseRagdoll)(uintptr_t ped, eRagdollTriggerTypes trigger, uintptr_t entity, float force) = nullptr;
}

export namespace CTaskSimpleNMHighFall
{
    struct Parameters
    {
        float pdStrengthPlayer;
        float pdStrengthAI;
        float hfBodyStiffness;
        float hfBodyDamping;
        float hfCutOffVelocity;
        float hfCatchFallTime;
        float hfArmsUp;
        float hfLegRadius;
        float hfLegAngularSpeed;
        float hfArmPeriod;
        float hfArmAmplitude;
        float hfAimAngle;
        float hfLegSideDistance;
        float hfFowardIKOffset;
        float hfFowardVelCompOnAngle;
        bool hfForwardRoll;
        bool hfOrientateBodyToFallDirection;
        bool hfUseZeroPose;
        uint8_t padding;
    };
    static_assert(sizeof(Parameters) == 0x40);

    enum class eHighFallType : int32_t
    {
        STANDARD = 0,
    };

    void* (__thiscall* Constructor)(void* storage, uint32_t minTime, uint32_t maxTime, const void* grabHelper, eHighFallType type) = nullptr;
    Parameters* ms_Parameters = nullptr;
}

export namespace ART::MessageParams
{
    constexpr size_t Size = 0xCC4;
    void (__thiscall* Constructor)(void* params) = nullptr;
    void (__thiscall* addBool)(void* params, const char* name, bool value) = nullptr;
    void (__thiscall* addFloat)(void* params, const char* name, float value) = nullptr;
    void (__thiscall* Destructor)(void* params) = nullptr;
}

export namespace rage::fragInstNM
{
    void (__thiscall* PostARTMessage)(void* fragInstNM, const char* messageName, const void* params) = nullptr;
}

export namespace NaturalMotion
{
    constexpr ptrdiff_t PedIntelligenceOffset = 0x224;
    ptrdiff_t FragInstNMOffset = 0;

    struct alignas(16) RagdollComponentMatrix
    {
        float values[16];
    };
    static_assert(sizeof(RagdollComponentMatrix) == 0x40);

    enum class RagdollComponent : int32_t
    {
        Buttocks = 0,
        Spine3 = 10,
        Neck = 11,
    };

    namespace armsWindmillAdaptive
    {
        struct Parameters
        {
            float armStiffness;
            float bodyStiffness;
            float period;
            float amplitude;
            float phase;
            bool disableOnImpact;
        };
    }

    namespace pedalLegs
    {
        struct Parameters
        {
            bool backPedal;
            float legStiffness;
            bool pedalLeftLeg;
            bool pedalRightLeg;
            float radius;
            float angularSpeed;
            float pedalOffset;
            float speedAsymmetry;
            bool adaptivePedal4Dragging;
            float radiusVariance;
            float legAngleVariance;
        };
    }

    void* (__thiscall* AllocateFromPoolInternal)(void* pool) = nullptr;
    bool (__cdecl* PostNMTaskInternal)(uintptr_t ped, uint32_t time, bool setPedFlag, void* task) = nullptr;
    bool (__thiscall* GetRagdollComponentMatrixInternal)(uintptr_t ped, RagdollComponentMatrix* matrix, int32_t component) = nullptr;
}

export namespace CWeaponData
{
    uintptr_t (__fastcall* getWeaponData)(uintptr_t weaponData, int edx) = nullptr;
}

export namespace CWeapon
{
    uintptr_t (__cdecl* getWeaponByType)(int weaponID) = nullptr;
}

export namespace RageDirect3DDevice9
{
    enum eTexture : uint32_t
    {
        unk,
        unk2,
        HDRTex,
    };

    IDirect3DDevice9** m_pRealDevice = nullptr;

    IDirect3DTexture9** g_TexturesBySampler = nullptr;

    IDirect3DTexture9* GetTexture(uint32_t index)
    {
        if (index < 272)
            return g_TexturesBySampler[index];
        return nullptr;
    }
}

export class CRenderPhaseDeferredLighting_SceneToGBuffer
{
public:
    static FusionFix::Event<>& OnBuildRenderList()
    {
        static FusionFix::Event<> BuildRenderListEvent;
        return BuildRenderListEvent;
    }
    static FusionFix::Event<>& OnAfterBuildRenderList()
    {
        static FusionFix::Event<> AfterBuildRenderListEvent;
        return AfterBuildRenderListEvent;
    }

    static inline SafetyHookInline shBuildRenderList{};
    static void __fastcall BuildRenderList(CBaseDC* _this, void* edx)
    {
        OnBuildRenderList().executeAll();
        shBuildRenderList.fastcall<void*>(_this, edx);
        OnAfterBuildRenderList().executeAll();
    }
};

export class CRenderPhaseDeferredLighting_LightsToScreen
{
public:
    static FusionFix::Event<>& OnBuildRenderList()
    {
        static FusionFix::Event<> BuildRenderListEvent;
        return BuildRenderListEvent;
    }
    static FusionFix::Event<rage::CLightSource*>& OnAfterCopyLight()
    {
        static FusionFix::Event<rage::CLightSource*> AfterCopyLightEvent;
        return AfterCopyLightEvent;
    }

    static inline SafetyHookInline shBuildRenderList{};
    static inline SafetyHookInline shCopyLight{};

    static void __fastcall BuildRenderList(CBaseDC* _this, void* edx)
    {
        OnBuildRenderList().executeAll();
        return shBuildRenderList.unsafe_fastcall(_this, edx);
    }

    static rage::CLightSource* __fastcall CopyLight(void* _this, void* edx, void* a2)
    {
        auto ret = shCopyLight.fastcall<rage::CLightSource*>(_this, edx, a2);
        OnAfterCopyLight().executeAll(ret);
        return ret;
    }
};

export class CRenderPhaseDrawScene
{
public:
    static FusionFix::Event<>& OnBuildRenderList()
    {
        static FusionFix::Event<> BuildRenderListEvent;
        return BuildRenderListEvent;
    }

    static inline SafetyHookInline shBuildRenderList{};
    static void __fastcall BuildRenderList(CBaseDC* _this, void* edx)
    {
        OnBuildRenderList().executeAll();
        shBuildRenderList.fastcall<void*>(_this, edx);
    }
};

export namespace CTxdStore
{
    rage::grcTexturePC* (__fastcall* getEntryByKey)(int* _this, void* edx, unsigned int a2);
    int* (__cdecl* at)(int);
}

export namespace CReplayMgr
{
    uint32_t* dword_11F7060 = nullptr;
    HANDLE* dword_12088B4 = nullptr;
    uint32_t* dword_1037720 = nullptr;
    uint32_t* dword_11F704C = nullptr;
}

// Game libraries
export int (__cdecl* game_rand)();

export uint8_t(*GTAIV_ENCRYPTION_KEY)[32] = nullptr;

export void* (*FindPlayerPed)(int32_t id);
export void* (*FindPlayerVehicle)(int32_t id);

export int32_t* pMenuTab;
export int32_t* _dwCurrentEpisode;
export void* (__stdcall* getNativeAddress)(uint32_t);
export const char* pszCurrentCutsceneName = nullptr;
export HWND gWnd;
export RECT gRect;
export bool bDynamicShadowsForTrees = true;
export bool bLoadingShown = false;
export int nTimecycleUnpauseTimer = 0;
export int nCameraUnpauseTimer1 = 0;
export int nCameraUnpauseTimer2 = 0;
export bool bHighResolutionShadows = false;
export bool bIsQUB3D = false;
export float fMenuBlur = 0.0f;
export bool bInSniperScope = false;
export bool bSpeedupSimRateCheat = false;
export eCamMode nCurrentCamera = NUM_CAM_MODES;

export auto currentEpisodePath() -> std::filesystem::path
{
    static constexpr auto episodicPaths = std::array{ "", "TLAD", "TBoGT" };
    static const auto moduleParentPath = GetModulePath(GetModuleHandleW(NULL)).parent_path();
    return moduleParentPath / episodicPaths[*_dwCurrentEpisode];
}

export namespace phMaterialGta
{
    enum FxGroup
    {
        _VOID,
        CONCRETE,
        STONE,
        PAVING_SLABS,
        BRICK_COBBLE,
        GRAVEL,
        MUD_SOFT,
        DIRT_DRY,
        SAND,
        SNOW,
        WOOD,
        METAL,
        CERAMICS,
        MARBLE,
        LAMINATE,
        CARPET_FABRIC,
        LINOLEUM,
        RUBBER,
        PLASTIC,
        CARDBOARD,
        PAPER,
        MATTRESS_FOAM,
        PILLOW_FEATHERS,
        GRASS,
        BUSHES,
        TREE_BARK_DARK,
        TREE_BARK_MEDIUM,
        TREE_BARK_LIGHT,
        FLOWERS,
        LEAVES_PILE,
        GLASS,
        WINDSCREEN,
        CAR_METAL,
        CAR_PLASTIC,
        WATER,
        GENERIC,
        PED_HEAD,
        PED_TORSO,
        PED_LIMB,
        PED_FOOT,
        TVSCREEN,
        VIDEOWALL,
        DEFAULT,
    };

    enum HeliFx
    {
        HELIFX_DEFAULT,
        HELIFX_SAND,
        HELIFX_DIRT,
        HELIFX_WATER,
    };

    #pragma pack(push, 8)
    struct phMaterial : rage::datBase
    {
        int field_4;
        const char* m_pszName;
    };

    struct phMaterialGta : phMaterial
    {
        float m_fFriction;
        float m_fElasticity;
        float m_fDensity;
        float m_fTyreGrip;
        float m_fWetGrip;
        int16_t m_wFxGroup;
        int16_t m_wHeliFx;
        float m_fFlammability;
        float m_fBurnTime;
        float m_fBurnStrenght;
        int m_nRoughness;
        float m_fPedDensity;
        int m_dwFlags;                        ///< 1 = SeeThru, 2 = ShootThru, 4 = IsWet
    };
    #pragma pack(pop)
}

export struct gtaRainEmitter
{
    float posX;
    float posY;
    float posZ;
    int unk1;
    float posRangeX;
    float posRangeY;
    float posRangeZ;
    int unk2;
    float LifeRangeOffsetX;
    float LifeRangeOffsetY;
    int unk3;
    int unk4;
    float velX;
    float velY;
    float velZ;
    int unk5;
    float velRangeX;
    float velRangeY;
    float velRangeZ;
    int posRelative;
    int AddCameraOffset;
    float collisionVelocityModifierX;
    float collisionVelocityModifierY;
    float collisionVelocityModifierZ;
    int unk6;
    int unk7;
    int unk8;
    int unk9;
    float collisionLifeModifierX;
    float collisionLifeModifierY;
    int unk10;
    int unk11;
    float collisionPositionModifierX;
    float collisionPositionModifierY;
    float collisionPositionModifierZ;
    int unk12;
    float gustSpacingX;
    float gustSpacingY;
    int unk13[6];
    float disperseRange;
    float disperseAmt;
    float inertia;
    float probablityPhase2;
};

export struct gtaRainRender
{
    float motionBlurAmt;
    float radius;
    float radiusVariance;
    float radius2;
    float radius2Variance;
    float lifeFadeX;
    float lifeFadeY;
    int useDirectional;
    int unk1;
    int unk2;
    int unk3;
    float tintColorX;
    float tintColorY;
    float tintColorZ;
    float tintColorW;
    float tintColorPhase2X;
    float tintColorPhase2Y;
    float tintColorPhase2Z;
    float tintColorPhase2W;
    float AnimStart;
    float AnimEnd;
    float NumFrames;
};

export namespace ShockingEvents
{
    enum eShockingEvents
    {
        DrivingOnPavement = 22,
        MadDriver = 23,
    };

    constexpr auto ShockingEventIndexSize = 4;
    constexpr auto ShockingEventDataFullSize = 52;
    constexpr auto ShockingEventSize = ShockingEventDataFullSize - ShockingEventIndexSize;
}

export class ISeasonal
{
public:
    virtual auto Init() -> void = 0;
    virtual auto Enable() -> void = 0;
    virtual auto Disable() -> void = 0;
};

export inline LONG getWindowWidth()
{
    return gRect.right - gRect.left;
}

export inline LONG getWindowHeight()
{
    return gRect.bottom - gRect.top;
}

#pragma pack(push, 1)
struct CImgFile
{
    int m_nTimeLow;
    int m_nTimeHigh;
    int field_8;
    int field_C;
    char pszFilename[128];
    int m_pDevice;
    int field_94;
    int m_hFile;
    char field_9C;
    char field_9D;
    char m_bEpisode;
    char m_bEpisodicContent;
}; VALIDATE_SIZE(CImgFile, 160);
#pragma pack(pop)

export namespace CGameConfigReader
{
    CImgFile(*ms_imgFiles)[255];
}

export int* dwSniperInverted = nullptr;

void* KeyboardBuffer = nullptr;
bool (__fastcall* pIsKeyboardKeyPressed)(void* buffer, void* edx, int keycode, int type, const char* hint) = nullptr;

export bool IsKeyboardKeyPressed(int vkeycode, int type = 1, const char* hint = nullptr)
{
    static auto VKToDIK = [](int vk) -> int
    {
        switch (vk)
        {
            case VK_LSHIFT: return 0x2A; // DIK_LSHIFT
            case VK_RSHIFT: return 0x36; // DIK_RSHIFT
            case VK_LCONTROL: return 0x1D; // DIK_LCONTROL
            case VK_RCONTROL: return 0x9D; // DIK_RCONTROL
            case VK_LMENU: return 0x38; // DIK_LALT
            case VK_RMENU: return 0xB8; // DIK_RALT
            case VK_RETURN: return 0x1C; // DIK_RETURN
            case VK_SPACE: return 0x39; // DIK_SPACE
            case VK_LEFT: return 0xCB; // DIK_LEFT
            case VK_UP: return 0xC8; // DIK_UP
            case VK_RIGHT: return 0xCD; // DIK_RIGHT
            case VK_DOWN: return 0xD0; // DIK_DOWN
            case VK_ESCAPE: return 0x01; // DIK_ESCAPE
            case VK_TAB: return 0x0F; // DIK_TAB
            case VK_BACK: return 0x0E; // DIK_BACK
            case VK_DELETE: return 0xD3; // DIK_DELETE
            case VK_HOME: return 0xC7; // DIK_HOME
            case VK_END: return 0xCF; // DIK_END
            case VK_PRIOR: return 0xC9; // DIK_PGUP
            case VK_NEXT: return 0xD1; // DIK_PGDN
            case VK_INSERT: return 0xD2; // DIK_INSERT
            case VK_F1: return 0x3B; // DIK_F1
            case VK_F2: return 0x3C; // DIK_F2
            case VK_F3: return 0x3D; // DIK_F3
            case VK_F4: return 0x3E; // DIK_F4
            case VK_F5: return 0x3F; // DIK_F5
            case VK_F6: return 0x40; // DIK_F6
            case VK_F7: return 0x41; // DIK_F7
            case VK_F8: return 0x42; // DIK_F8
            case VK_F9: return 0x43; // DIK_F9
            case VK_F10: return 0x44; // DIK_F10
            case VK_F11: return 0x57; // DIK_F11
            case VK_F12: return 0x58; // DIK_F12
            case 'A': return 0x1E;
            case 'B': return 0x30;
            case 'C': return 0x2E;
            case 'D': return 0x20;
            case 'E': return 0x12;
            case 'F': return 0x21;
            case 'G': return 0x22;
            case 'H': return 0x23;
            case 'I': return 0x17;
            case 'J': return 0x24;
            case 'K': return 0x25;
            case 'L': return 0x26;
            case 'M': return 0x32;
            case 'N': return 0x31;
            case 'O': return 0x18;
            case 'P': return 0x19;
            case 'Q': return 0x10;
            case 'R': return 0x13;
            case 'S': return 0x1F;
            case 'T': return 0x14;
            case 'U': return 0x16;
            case 'V': return 0x2F;
            case 'W': return 0x11;
            case 'X': return 0x2D;
            case 'Y': return 0x15;
            case 'Z': return 0x2C;
            case '0': return 0x0B;
            case '1': return 0x02;
            case '2': return 0x03;
            case '3': return 0x04;
            case '4': return 0x05;
            case '5': return 0x06;
            case '6': return 0x07;
            case '7': return 0x08;
            case '8': return 0x09;
            case '9': return 0x0A;
            default: return -1;
        }
    };

    int dik = VKToDIK(vkeycode);
    if (dik != -1)
    {
        return pIsKeyboardKeyPressed(KeyboardBuffer, nullptr, dik, type, hint);
    }
    else
    {
        return (GetAsyncKeyState(vkeycode) & 0x8000) != 0;
    }
}

export namespace CPhysical
{
    void (__fastcall* GetLocalSpeed)(void*, void*, float*, float*, char, int) = nullptr;
    float* (__fastcall* GetTurnSpeed)(void*, void*, float*);
}

export namespace CPhysics
{
    void (__stdcall* ScanForBuildings)() = nullptr;
    void (*UpdateRequestList)() = nullptr;
    void (*ResetNumPoolGameCollisions)() = nullptr;
    int* ms_NumTimeSlices = nullptr;
    void (__cdecl* PreSimUpdate)(float TimeStep, int NumTimeSlices) = nullptr;
    void (__cdecl* SimUpdate)(float TimeStep) = nullptr;
    void (__cdecl* PostSimUpdate)(int NumTimeSlices, float TimeStep) = nullptr;
    void (__stdcall* IterateOverManifolds)() = nullptr;
}

export namespace CWorld
{
    int* ms_listProcessControlPtrs = nullptr;
}

export namespace CCamera
{
    bool (__cdecl* isScreenFadedOut)() = nullptr;
}

export namespace CTreeImposters
{
    float* ms_windAng = nullptr;
}

export namespace CPhoneMgr
{
    bool* bDisplayMobile = nullptr;
}

export namespace CGameLogic
{
    int32_t* GameState = nullptr;
}

export namespace CRandom
{
    int (__cdecl* GetRandomNumberInRange)(int a1, int a2) = nullptr;
}

export namespace CTaskSimpleMovePlayer
{
    bool* ms_bDefaultNoSprintingInInteriors = nullptr;
}

export namespace CRenderPhase
{
    int32_t* sm_pCurrent = nullptr;
}

export namespace audCutsceneAudioEntity
{
    int (__thiscall* GetPlayTimeMs)(uint8_t*) = nullptr;
}

export namespace CCutsceneManager
{
    uint32_t* ms_State = nullptr;

    bool IsRunning()
    {
        return ms_State != 0;
    }

    float* ms_fTimePassedSinceLastAudioStart = nullptr;
}

struct CStreamingInfoManager
{
    int* m_StreamingFiles;
    int m_NumStreamingFiles;
    int* field_8[6];

    int m_ResourceVirtualMax;
    int m_VirtualUsed;
    int m_ResourceVirtualUsed;

    int m_ResourcePhysicalAvailable;
    int m_PhysicalUsed;
    int m_ResourcePhysicalUsed;

    int m_NumRequests;
    int m_NumRealRequests;
    int m_NumPriorityRequests;
    int field_44;
    int m_Device;
};

export namespace CStreamingEngine
{
    CStreamingInfoManager* ms_info = nullptr;
}

export namespace CRenderer
{
    uint32_t* ms_canPreRender = nullptr;
    void (__cdecl* AddToDrawListEntityListShadow)(int32_t, int32_t, int32_t, int32_t, int32_t) = nullptr;
}

export class CTimer
{
public:
    static inline float* fTimeStep;
    static inline float* fCamTimeStep;
    static inline float* m_fTimeScale;
    static inline float* m_fTimeScaleScript;
    static inline float* m_gameTime;
    static inline float* m_systemTime;
    static inline bool* ms_bUserPause;
    static inline bool* ms_bScriptPause;
    static inline uint32_t* m_snTimeInMilliseconds;
    static inline uint32_t* m_frameCount;

    // Everything below here is new
    static inline uint32_t m_logicalFrameCount;
    static inline uint32_t m_logicalFramesPassed;

    static uint32_t GetLogicalFrameCount() { return m_logicalFrameCount; }
    static uint32_t GetLogicalFramesPassed() { return m_logicalFramesPassed; }

    static inline SafetyHookInline shInit = {};
    static inline void __cdecl Init()
    {
        m_logicalFrameCount = 0;
        m_logicalFramesPassed = 0;

        shInit.unsafe_ccall();
    }

    static inline injector::hook_back<bool(*)()> hbIsUserPaused;
    static inline bool IsCameraBaseProcessingUserPaused()
    {
        if (nCameraUnpauseTimer1 > 0)
        {
            nCameraUnpauseTimer1--;

            return false;
        }

        return hbIsUserPaused.fun();
    }

    static inline injector::hook_back<int(*)()> hbIsGamePaused;
    static inline int IsCameraBaseProcessingGamePaused()
    {
        if (nCameraUnpauseTimer2 > 0)
        {
            nCameraUnpauseTimer2--;

            return 0;
        }

        return hbIsGamePaused.fun();
    }

    static inline int AreVisualEffectUpdatesGamePaused()
    {
        if (nTimecycleUnpauseTimer > 0)
        {
            nTimecycleUnpauseTimer--;

            return 0;
        }

        return hbIsGamePaused.fun();
    }
};

export enum eControllerButtons
{
    BUTTON_BUMPER_LEFT = 4,
    BUTTON_TRIGGER_LEFT = 5,
    BUTTON_BUMPER_RIGHT = 6,
    BUTTON_TRIGGER_RIGHT = 7,
    BUTTON_DPAD_UP = 8,
    BUTTON_DPAD_DOWN = 9,
    BUTTON_DPAD_LEFT = 10,
    BUTTON_DPAD_RIGHT = 11,
    BUTTON_START = 12,
    BUTTON_BACK = 13,
    BUTTON_X = 14,
    BUTTON_Y = 15,
    BUTTON_A = 16,
    BUTTON_B = 17,
    BUTTON_STICK_LEFT = 18,
    BUTTON_STICK_RIGHT = 19,
};

export namespace UAL
{
    bool (WINAPI* GetOverloadPathW)(wchar_t* out, size_t out_size) = nullptr;
    bool (WINAPI* GetOverloadedFilePathW)(const wchar_t* file, wchar_t* out, size_t outSize) = nullptr;
    bool (WINAPI* AddVirtualPathForOverloadW)(const wchar_t* original, const wchar_t* target, int priority) = nullptr;
    bool (WINAPI* AddVirtualFileForOverloadW)(const wchar_t* virtualPath, const uint8_t* data, size_t size, int priority) = nullptr;
}

class Common
{
public:
    Common()
    {
        ModuleList dlls;
        dlls.Enumerate(ModuleList::SearchLocation::LocalOnly);
        for (auto& e : dlls.m_moduleList)
        {
            auto m = std::get<HMODULE>(e);
            if (IsModuleUAL(m))
            {
                UAL::GetOverloadPathW = (decltype(UAL::GetOverloadPathW))GetProcAddress(m, "GetOverloadPathW");
                UAL::GetOverloadedFilePathW = (decltype(UAL::GetOverloadedFilePathW))GetProcAddress(m, "GetOverloadedFilePathW");
                UAL::AddVirtualPathForOverloadW = (decltype(UAL::AddVirtualPathForOverloadW))GetProcAddress(m, "AddVirtualPathForOverloadW");
                UAL::AddVirtualFileForOverloadW = (decltype(UAL::AddVirtualFileForOverloadW))GetProcAddress(m, "AddVirtualFileForOverloadW");
                break;
            }
        }

        auto pattern = find_pattern("56 57 8B F9 8B 07 FF 50 08 25", "56 8B F1 8B 06 8B 50 08 57 FF D2 25");
        CBaseDC::AppendAddr = pattern.get_first(0);

        pattern = find_pattern("53 56 57 8B 7C 24 10 FF 74 24 14", "8B 44 24 08 56 57 8B 7C 24 0C 8B F7");
        CBaseDC::operator_newAddr = pattern.get_first(0);

        pattern = find_pattern("56 57 8B F9 E8 ? ? ? ? 8B 35 ? ? ? ? FF 04 B5", "56 8B F1 E8 ? ? ? ? 8B 0D ? ? ? ? 83 04 8D");
        CShaderFx_PushForcedTechnique::DrawCommandAddr = pattern.get_first();

        pattern = find_pattern("56 8B 35 ? ? ? ? 8B 0C B5", "A1 ? ? ? ? 8B 0C 85 ? ? ? ? 8D 14 41");
        CShaderFx_PopForcedTechnique::DrawCommandAddr = pattern.get_first();

        _dwCurrentEpisode = *find_pattern("83 3D ? ? ? ? ? 75 0F 6A 02", "89 35 ? ? ? ? 89 35 ? ? ? ? 6A 00 6A 01").get_first<int32_t*>(2);

        pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 59 05 ? ? ? ? 8B 43 20 53", "F3 0F 10 05 ? ? ? ? F3 0F 59 44 24 ? 83 C4 04 83 7C 24");
        CTimer::fTimeStep = *pattern.get_first<float*>(4);

        pattern = find_pattern("F3 0F 11 0D ? ? ? ? 74 ? 80 3D", "F3 0F 11 05 ? ? ? ? 74 ? 80 3D ? ? ? ? ? 74 ? D9 05");
        CTimer::fCamTimeStep = *pattern.get_first<float*>(4);

        pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 11 44 24 ? 56 E8 ? ? ? ? 8B 0D", "F3 0F 11 05 ? ? ? ? F3 0F 10 05 ? ? ? ? 56 F3 0F 11 44 24 ? E8 ? ? ? ? 8B 0D");
        CTimer::m_fTimeScale = *pattern.get_first<float*>(4);

        pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 10 0D ? ? ? ? 0F 2F C8 F3 0F 11 44 24", "F3 0F 10 05 ? ? ? ? 0F 2F C8 77 ? F3 0F 10 05 ? ? ? ? 0F 2F C8");
        CTimer::m_fTimeScaleScript = *pattern.get_first<float*>(4);

        pattern = find_pattern("F3 0F 10 05 ? ? ? ? F3 0F 59 05 ? ? ? ? F3 0F 58 44 24 ? 5F", "F3 0F 10 05 ? ? ? ? F3 0F 59 05 ? ? ? ? F3 0F 58 44 24 ? F3 0F 11 07");
        CTimer::m_gameTime = *pattern.get_first<float*>(4);

        pattern = find_pattern("F3 0F 10 05 ? ? ? ? EB ? 66 0F 6E C0", "F3 0F 10 05 ? ? ? ? EB ? F3 0F 2A C0");
        CTimer::m_systemTime = *pattern.get_first<float*>(4);

        pattern = hook::pattern("0F B6 0D ? ? ? ? 0F B6 C0 0B C1");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CTimer::ms_bUserPause = *pattern.get_first<bool*>(3);
            CTimer::ms_bScriptPause = *pattern.get_first<bool*>(15);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("0F B6 0D ? ? ? ? 0F B6 15 ? ? ? ? 33 C0 0B C1");
            CTimer::ms_bUserPause = *pattern.get_first<bool*>(3);
            CTimer::ms_bScriptPause = *pattern.get_first<bool*>(10);
        }

        pattern = find_pattern("A1 ? ? ? ? A3 ? ? ? ? EB 3A", "A1 ? ? ? ? 39 05 ? ? ? ? 76 1F");
        CTimer::m_snTimeInMilliseconds = *pattern.get_first<uint32_t*>(1);

        pattern = find_pattern("FF 05 ? ? ? ? F3 0F 2C C0 F3 0F 10 05", "83 05 ? ? ? ? ? D9 3C 24");
        CTimer::m_frameCount = *pattern.get_first<uint32_t*>(2);

        pattern = find_pattern("83 3D ? ? ? ? ? 74 17 8B 4D 14", "83 3D ? ? ? ? ? 74 15 8B 44 24 1C", "83 3D ? ? ? ? ? 74 EF");
        rage::grcDevice::ms_pD3DDevice = *pattern.get_first<IDirect3DDevice9**>(2);

        pattern = find_pattern("89 15 ? ? ? ? 89 0D ? ? ? ? 89 15 ? ? ? ? A3 ? ? ? ? E8", "8B 0D ? ? ? ? 89 4C 24 04 DB 44 24 04 D9 7C 24 04 0F B7 44 24 ? D8 0E");
        rage::grcDevice::ms_nActiveWidth = *pattern.get_first<int32_t*>(2);

        pattern = find_pattern("A3 ? ? ? ? A3 ? ? ? ? A1 ? ? ? ? 85 C9", "A1 ? ? ? ? 85 C0 74 1F F3 0F 2A 05");
        rage::grcDevice::ms_nActiveHeight = *pattern.get_first<int32_t*>(1);

        pattern = hook::pattern("80 3D ? ? ? ? ? 74 4B E8 ? ? ? ? 84 C0");
        CMenuManager::m_MenuActive = *pattern.get_first<bool*>(2);

        rage::scrEngine::ms_dwNativeTableSize = *find_pattern<2>("8B 35 ? ? ? ? 85 F6 75 06 33 C0 5E C2 04 00 53 57 8B 7C 24 10", "8B 3D ? ? ? ? 85 FF 75 04 33 C0 5F C3").count(2).get(0).get<uint32_t*>(2);
        rage::scrEngine::ms_pNatives = *find_pattern<2>("8B 1D ? ? ? ? 8B CF 8B 04 D3 3B C7 74 19 8D 64 24 00 85 C0", "8B 1D ? ? ? ? 8B CE 8B 04 D3 3B C6 74 17 85 C0").count(2).get(0).get<uint32_t**>(2);

        pattern = find_pattern("A3 ? ? ? ? A1 ? ? ? ? 33 DB F7 E7 0F 90 C3 6A 00", "A3 ? ? ? ? A1 ? ? ? ? 33 C9 BA ? ? ? ? F7 E2 0F 90 C1 6A 00 6A 10");
        rage::scrProgram::ms_pGlobals = *pattern.get_first<uintptr_t**>(1);
        rage::scrProgram::ms_pGlobalsSize = *pattern.get_first<uint32_t*>(6);

        pattern = find_pattern("80 3D ? ? ? ? ? 53 56 8A FA", "80 3D ? ? ? ? ? 53 8A 5C 24 1C");
        CMenuManager::bLoadscreenShown = *pattern.get_first<uint8_t*>(2);

        pattern = hook::pattern("56 8B 35 ? ? ? ? 85 F6 75 06");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            getNativeAddress = pattern.count(2).get(1).get<void* (__stdcall)(uint32_t)>(0);

        pattern = find_pattern("8B 0D ? ? ? ? 53 56 33 F6", "53 56 8B 35 ? ? ? ? 33 D2");
        rage::grcDevice::RegisterDeviceCallbacks = pattern.get_first<void(__cdecl)(rage::grcDevice::Functor0, rage::grcDevice::Functor0)>(0);

        pattern = find_pattern("8B 44 24 04 56 8B F1 85 C0 74 38", "8B 44 24 04 85 C0 56 8B F1 74 38");
        rage::grcDevice::SetCallbackAddr = pattern.get_first<void*>(0);

        pattern = find_pattern("BE ? ? ? ? 8D 44 24 0C 50 8D 46 10 50", "BE ? ? ? ? 8D 44 24 0C 50 8D 4E 10 51");
        CGameConfigReader::ms_imgFiles = *pattern.get_first<decltype(CGameConfigReader::ms_imgFiles)>(1);

        pattern = find_pattern("89 3D ? ? ? ? A3 ? ? ? ? C7 05", "89 1D ? ? ? ? A3 ? ? ? ? 89 35");
        rage::grcWindow::ms_nActiveWidth = *pattern.get_first<int32_t*>(2);
        rage::grcWindow::ms_nActiveHeight = *pattern.get_first<int32_t*>(7);

        pattern = find_pattern("C7 05 ? ? ? ? ? ? ? ? A1 ? ? ? ? 85 C0 74 ? 80 38 ? 74 ? 6A ? 6A ? 50 E8 ? ? ? ? 83 C4 ? A3", "89 35 ? ? ? ? A1 ? ? ? ? 3B C6 74 ? 80 38");
        rage::grcWindow::ms_nActiveRefreshrate = *pattern.get_first<int32_t*>(2);

        pattern = find_pattern("80 3D ? ? ? ? ? 74 0E 68 ? ? ? ? 53", "80 3D ? ? ? ? ? 74 13 68");
        rage::grcWindow::ms_bWindowed = *pattern.get_first<bool*>(2);

        pattern = find_pattern("80 3D ? ? ? ? ? 74 07 BF", "80 3D ? ? ? ? ? 74 07 B8 ? ? ? ? EB 02 33 C0 8B 55 F4");
        rage::grcWindow::ms_bOnTop = *pattern.get_first<bool*>(2);

        pattern = find_pattern("C6 05 ? ? ? ? ? 85 C0 74 02 FF D0 E8", "C6 05 ? ? ? ? ? 74 02 FF D0 C6 05");
        rage::grcWindow::ms_bFocusLost = *pattern.get_first<bool*>(2);

        pattern = find_pattern("80 3D ? ? ? ? ? 74 29 80 3D ? ? ? ? ? 75 1A", "80 3D ? ? ? ? ? 74 2F 80 3D ? ? ? ? ? 75 20");
        rage::grcDevice::ms_bNoBlockOnLostFocus = *pattern.get_first<bool*>(2);

        pattern = find_pattern("8B 35 ? ? ? ? 75 14", "8B 3D ? ? ? ? 75 14 6A 00");
        rage::pCurrentViewport = *pattern.get_first<rage::grcViewport**>(2);

        pattern = find_pattern("EB 02 33 C0 A3 ? ? ? ? E8 ? ? ? ? 83 EC 0C", "EB 02 33 C0 A3 ? ? ? ? E8 ? ? ? ? E8 ? ? ? ? 5E");
        rage::grcTextureFactory::g_pTextureFactory = *pattern.get_first<rage::grcTextureFactoryPC**>(5);

        pattern = find_pattern("A3 ? ? ? ? FF 35 ? ? ? ? 8B 01 FF 35 ? ? ? ? 6A 03 68 ? ? ? ? FF 50 38 8B 0D", "A3 ? ? ? ? 8B 01 8B 40 38 6A 03 68 ? ? ? ? FF D0 8B 0D ? ? ? ? A3 ? ? ? ? 8B 11 8B 52 38");
        CViewport3DScene::pGBufferRTs = *pattern.get_first<rage::grcRenderTargetPC**>(1);

        pattern = find_pattern("A3 ? ? ? ? FF 35 ? ? ? ? C7 44 24 ? ? ? ? ? 8B 01", "A3 ? ? ? ? C7 44 24 ? ? ? ? ? 8B 01 8B 40 38 6A 03 68 ? ? ? ? FF D0 80 7C 24");
        CViewport3DScene::pStencilRT = *pattern.get_first<rage::grcRenderTargetPC**>(1);

        pattern = find_pattern("55 8B EC 83 E4 F0 81 EC ? ? ? ? 8B 0D ? ? ? ? 53 0F B7 41 04", "55 8B EC 83 E4 F0 81 EC ? ? ? ? A1 ? ? ? ? 33 C4 89 84 24 ? ? ? ? 8B 0D ? ? ? ? 0F B7 41 04");
        TimeCycle::Initialise = pattern.get_first<void(__cdecl)()>(0);

        pattern = find_pattern("68 ? ? ? ? E8 ? ? ? ? 68 ? ? ? ? C7 05 ? ? ? ? ? ? ? ? E8 ? ? ? ? A1 ? ? ? ? 68");
        TimeCycle::InitialiseModifiers = pattern.get_first<void(__cdecl)()>(0);

        pattern = find_pattern("F3 0F 11 05 ? ? ? ? F3 0F 10 4F", "F3 0F 11 05 ? ? ? ? D9 05 ? ? ? ? F3 0F 10 43");
        TimeCycle::m_InteriorBlendStrength = *pattern.get_first<float*>(4);

        pattern = find_pattern("56 57 6A 00 FF 74 24 10 8B F9 E8 ? ? ? ? 0F B7 77 0C", "8B 44 24 04 56 57 6A 00 50 8B F9");
        rage::grmShaderInfo::getParamIndex = (decltype(rage::grmShaderInfo::getParamIndex))pattern.get_first(0);

        pattern = find_pattern("56 6A 00 FF 74 24 0C E8 ? ? ? ? 8B 35", "8B 44 24 04 56 6A 00 50 E8 ? ? ? ? 8B 35");
        rage::grmShaderInfo::getGlobalParameterIndexByName = pattern.get_first<int(__cdecl)(const char*)>(0);

        pattern = find_pattern("8B 54 24 08 85 D2 74 62", "56 8B 74 24 0C 85 F6 74 62");
        rage::grmShaderInfo::shsub_436D70 = safetyhook::create_inline(pattern.get_first(0), rage::grmShaderInfo::setShaderParam);

        pattern = find_pattern("A1 ? ? ? ? 83 EC ? 56 85 C0 74 ? FF 74 24", "A1 ? ? ? ? 83 EC ? 85 C0 53 74");
        rage::grmShaderFx::RegisterTechniqueGroup = (decltype(rage::grmShaderFx::RegisterTechniqueGroup))pattern.get_first(0);

        // Workaround for car reflections. 1.2.0.x: this loop sets its parameters through another function,
        // which the hook above doesn't touch
        pattern = hook::pattern("F3 0F 11 44 24 ? E8 ? ? ? ? 83 C6 ? 3B F3");
        if (!pattern.empty()) // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            injector::MakeCALL(pattern.get_first(6), rage::grmShaderInfo::setShaderParamOriginal, true);
        }

        pattern = find_pattern("89 0D ? ? ? ? 8B 01 FF 50 ? C7 05", "89 0D ? ? ? ? 8B 01 8B 50");
        CRenderPhase::sm_pCurrent = *pattern.get_first<int32_t*>(2);

        pattern = find_pattern("55 8B EC 83 E4 F0 81 EC ? ? ? ? 53 8B D9 56 F7 83", "55 8B EC 83 E4 F0 81 EC ? ? ? ? 53 56 57 8B F9 33 DB");
        CRenderPhaseDeferredLighting_LightsToScreen::shBuildRenderList = safetyhook::create_inline(pattern.get_first(), CRenderPhaseDeferredLighting_LightsToScreen::BuildRenderList);

        pattern = hook::pattern("51 56 8B F1 83 BE ? ? ? ? ? 0F 84 ? ? ? ? 68");
        CRenderPhaseDeferredLighting_SceneToGBuffer::shBuildRenderList = safetyhook::create_inline(pattern.get_first(0), CRenderPhaseDeferredLighting_SceneToGBuffer::BuildRenderList);

        pattern = find_pattern("E8 ? ? ? ? F3 0F 10 44 24 ? 51 F3 0F 11 04 24 56 E8 ? ? ? ? 83 C4 08 FF 05", "E8 ? ? ? ? D9 44 24 0C 51 D9 1C 24 56 E8 ? ? ? ? 83 C4 08");
        CRenderPhaseDeferredLighting_LightsToScreen::shCopyLight = safetyhook::create_inline(injector::GetBranchDestination(pattern.get_first()).get<void*>(), CRenderPhaseDeferredLighting_LightsToScreen::CopyLight);

        pattern = find_pattern("55 8B EC 83 E4 F0 83 EC 18 56 57 8B F9 83 BF", "55 8B EC 83 E4 F0 83 EC 24 53 56 8B D9 83 BB");
        CRenderPhaseDrawScene::shBuildRenderList = safetyhook::create_inline(pattern.get_first(0), CRenderPhaseDrawScene::BuildRenderList);

        pattern = hook::pattern("F3 0F 11 05 ? ? ? ? A3 ? ? ? ? A3 ? ? ? ? A3 ? ? ? ? F3 0F 11 0D");
        if (pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            pattern = hook::pattern("F3 0F 11 05 ? ? ? ? E8 ? ? ? ? 84 C0 74 15 E8 ? ? ? ? 84 C0");
        CWeather::Rain = *pattern.get_first<float*>(4);

        pattern = find_pattern("A1 ? ? ? ? 83 C4 08 8B CF 68 ? ? ? ? 89", "A1 ? ? ? ? 80 3F 04");
        CWeather::OldWeatherType = *pattern.get_first<CWeather::eWeatherType*>(1);

        pattern = find_pattern("A1 ? ? ? ? 89 46 4C A1", "A1 ? ? ? ? 77 05 A1 ? ? ? ? 80 3F 04");
        CWeather::NewWeatherType = *pattern.get_first<CWeather::eWeatherType*>(1);

        pattern = hook::pattern("F3 0F 10 05 ? ? ? ? 8B 44 24 0C 8B 4C 24 04");
        CWeather::InterpolationValue = *pattern.get_first<float*>(4);

        pattern = find_pattern("BF ? ? ? ? F3 AB B8", "BF ? ? ? ? F3 AB B8 ? ? ? ? B9");
        RageDirect3DDevice9::g_TexturesBySampler = *pattern.get_first<IDirect3DTexture9**>(1);

        pattern = find_pattern("81 EC ? ? ? ? 8D 04 24 68 ? ? ? ? FF B4 24", "8B 44 24 04 81 EC ? ? ? ? 68");
        rage::grcTextureFactoryPC::shCreateTexture = safetyhook::create_inline(pattern.get_first(0), rage::grcTextureFactoryPC::CreateTexture);

        pattern = find_pattern("53 8B 5C 24 08 56 33 F6 57 39 35 ? ? ? ? 7E 25 8B 3C B5", "53 8B 5C 24 08 56 57 33 FF 39 3D", "53 8B 5C 24 08 56 33 F6 39 35 ? ? ? ? 57 7E 29 8B 3C B5 ? ? ? ? 8B 07 8B 50 14 53 8B CF FF D2 50 E8 ? ? ? ? 83 C4 08 85 C0");
        rage::grcTextureFactoryPC::shCreateRT = safetyhook::create_inline(pattern.get_first(0), rage::grcTextureFactoryPC::CreateRT);

        pattern = find_pattern("53 55 56 57 8B F9 85 FF 74 3F", "53 55 8B 6C 24 0C 56 57 EB 06 8D 9B 00 00 00 00 0F B7 51 14 33 FF 83 EA 01 78 26 8B 59 10", "85 C9 53 55 56 57 74 40 8B 6C 24 14 8D 64 24 00");
        CTxdStore::getEntryByKey = pattern.get_first<rage::grcTexturePC * (__fastcall)(int*, void*, unsigned int)>(0);

        pattern = find_pattern("55 8B EC 83 E4 ? 83 EC ? F3 0F 10 05 ? ? ? ? 56 8B 75 ? 0F 57 DB F3 0F 10 0E 0F 2E CB 57 9F 8B F9 F3 0F 11 44 24 ? F6 C4 ? 7A ? 0F 28 CB F3 0F 11 44 24", "55 8B EC 83 E4 ? 0F 57 D2 83 EC ? 56 57");
        rage::Matrix34::FromEulersXYZ = pattern.get_first<void(__fastcall)(float*, void*, float*)>(0);

        pattern = hook::pattern("68 ? ? ? ? 68 ? ? ? ? 68 ? ? ? ? 68 ? ? ? ? E8 ? ? ? ? 8B C8 E8 ? ? ? ? A3 ? ? ? ? 5E");
        CTxdStore::at = (int* (__cdecl*)(int))injector::ReadMemory<uint32_t>(pattern.get_first(1), true);

        pattern = find_pattern("A3 ? ? ? ? C7 05 ? ? ? ? ? ? ? ? E8 ? ? ? ? A1", "A3 ? ? ? ? C7 05 ? ? ? ? ? ? ? ? E8 ? ? ? ? 8B 0D");
        RageDirect3DDevice9::m_pRealDevice = *pattern.get_first<IDirect3DDevice9**>(1);

        // CFrontEnd::CheckForBackInput, same in all versions. The menu API hooks the other reads of the menu screen
        // that could be used here, possibly before this runs.
        pattern = hook::pattern("A1 ? ? ? ? 83 F8 31 74 05 83 F8 3E 75 1A");
        pMenuTab = *pattern.get_first<int32_t*>(1);

        pattern = find_pattern("E8 ? ? ? ? 84 C0 75 44 38 05 ? ? ? ? 74 26", "E8 ? ? ? ? 84 C0 75 42 38 05");
        CCamera::isWidescreenBordersActive = (bool(*)())injector::GetBranchDestination(pattern.get_first(0)).get();

        pattern = hook::pattern("A3 ? ? ? ? 8B 44 24 ? A3 ? ? ? ? 8B 44 24 ? A3 ? ? ? ? A1");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CClock::ms_nGameClockHours = *pattern.get_first<uint8_t*>(1);
            CClock::ms_nGameClockMinutes = *pattern.get_first<uint8_t*>(10);
            CClock::ms_nGameClockSeconds = *pattern.get_first<uint16_t*>(19);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("A3 ? ? ? ? 8B 44 24 ? 89 0D ? ? ? ? 8B 0D");
            CClock::ms_nGameClockHours = *pattern.get_first<uint8_t*>(11);
            CClock::ms_nGameClockMinutes = *pattern.get_first<uint8_t*>(23);
            CClock::ms_nGameClockSeconds = *pattern.get_first<uint16_t*>(28);
        }

        pattern = find_pattern("83 3D ? ? ? ? ? 8D 81 ? ? ? ? 75 ? 8D 81 ? ? ? ? 50", "83 3D ? ? ? ? ? 74 ? 8D 8B");
        dwSniperInverted = *pattern.get_first<int*>(2);

        pattern = find_pattern("8B 44 24 04 85 C0 75 18 A1", "8B 44 24 ? 85 C0 75 ? A1 ? ? ? ? 83 F8 ? 74");
        FindPlayerPed = (decltype(FindPlayerPed))pattern.get_first();

        pattern = hook::pattern("8B 44 24 04 85 C0 75 15 A1 ? ? ? ? 83 F8 FF 75 04 33 C0 EB 07");
        FindPlayerVehicle = (decltype(FindPlayerVehicle))pattern.get_first();

        pattern = find_pattern("8B 0D ? ? ? ? 83 C4 ? 50 E8 ? ? ? ? 85 C0 74", "8B 3D ? ? ? ? 8B CE FF D2 6A ? 6A ? 6A ? 2B 07");
        pObjectsPool = *pattern.get_first<decltype(pObjectsPool)>(2);

        pattern = find_pattern("8B 0D ? ? ? ? C6 46");
        pTaskPool = *pattern.get_first<decltype(pTaskPool)>(2);

        pattern = find_pattern("8B 3D ? ? ? ? 8B F1 8B 47", "8B 15 ? ? ? ? 81 EC ? ? ? ? 8B C1");
        pPedPool = *pattern.get_first<decltype(pPedPool)>(2);

        pattern = find_pattern("8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 ? 80 7C 24 ? ? 75", "8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 ? 8B C8 E8 ? ? ? ? E9 ? ? ? ? 33 F6");
        pCamPool = *pattern.get_first<decltype(pCamPool)>(2);

        pattern = find_pattern("8B 15 ? ? ? ? 46 3B 72 ? 7C ? 5E", "8B 3D ? ? ? ? 8B CE FF D2 6A ? 6A ? 6A ? EB");
        pVehiclePool = *pattern.get_first<decltype(pVehiclePool)>(2);

        pattern = find_pattern("68 ? ? ? ? E8 ? ? ? ? 83 C4 ? 85 C0 0F 85 ? ? ? ? F3 0F 10 3D");
        pszCurrentCutsceneName = *pattern.get_first<const char*>(1);

        pattern = find_pattern("FF 35 ? ? ? ? E8 ? ? ? ? 83 C4 ? 85 C0 79", "8B 0D ? ? ? ? 53 51 E8 ? ? ? ? 83 C4 ? 84 C0");
        CMenu::m_pMenuID = *pattern.get_first<int*>(2);

        pattern = find_pattern("8B 44 24 ? 83 F8 ? 74 ? 8B 0C 85 ? ? ? ? 85 C9 74 ? 80 B8 ? ? ? ? ? 74 ? 8B 81 ? ? ? ? C3 B8", "8B 4C 24 ? 83 F9 ? 74 ? 8B 04 8D ? ? ? ? 85 C0 74 ? 80 B9 ? ? ? ? ? 74 ? 8B 80 ? ? ? ? C3 B8");
        CMenu::m_pGetSelectedItem = (decltype(CMenu::m_pGetSelectedItem))pattern.get_first();

        pattern = find_pattern("B9 ? ? ? ? E8 ? ? ? ? 83 C4 ? 83 BC 24", "25 ? ? ? ? 53 55 56 0B C1");
        GTAIV_ENCRYPTION_KEY = reinterpret_cast<uint8_t(*)[32]>(*pattern.get_first<void*>(1));

        pattern = hook::pattern("E8 ? ? ? ? 85 C0 74 29 6A 00");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CPlayer::getLocalPlayerPed = (uintptr_t(*)())injector::GetBranchDestination(pattern.get_first(0)).as_int();
            CPlayer::findPlayerCar = (uintptr_t(*)())injector::GetBranchDestination(pattern.get_first(11)).as_int();
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("E8 ? ? ? ? 85 C0 74 2A 53 E8");
            CPlayer::getLocalPlayerPed = (uintptr_t(*)())injector::GetBranchDestination(pattern.get_first(0)).as_int();
            CPlayer::findPlayerCar = (uintptr_t(*)())injector::GetBranchDestination(pattern.get_first(10)).as_int();
        }

        pattern = hook::pattern("E8 ? ? ? ? 8A 88 6E 28 00 00 32 88 6C 28 00 00 80 F9 7F");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            CPlayerPed::GetControlFromPlayer = reinterpret_cast<decltype(CPlayerPed::GetControlFromPlayer)>(
                injector::GetBranchDestination(pattern.get_first(0)).as_int());
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("80 B9 18 02 00 00 00 75 0E 80 B9 19 02 00 00 00 74 05 E9 ? ? ? ? 33 C0 C3");
            CPlayerPed::GetControlFromPlayer = reinterpret_cast<decltype(CPlayerPed::GetControlFromPlayer)>(pattern.get_first(0));
        }

        pattern = hook::pattern("68 19 04 00 00 83 C1 44 E8 ? ? ? ? 80");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
            CTaskManager::FindActiveTaskByType = reinterpret_cast<decltype(CTaskManager::FindActiveTaskByType)>(
                injector::GetBranchDestination(pattern.get_first(8)).as_int());
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("55 56 57 33 FF 8B E9 33 C0 8D A4 24 00 00 00 00 39 7C 85 00");
            CTaskManager::FindActiveTaskByType = reinterpret_cast<decltype(CTaskManager::FindActiveTaskByType)>(pattern.get_first());
        }

        pattern = find_pattern("55 8B EC 83 E4 F0 83 EC 48 56 57 E8 ? ? ? ? 84 C0 74 31 8B 7D 08 8B 75 0C", "55 8B EC 83 E4 F0 83 EC 34 53 56 57 E8 ? ? ? ? 84 C0 74 31");
        CTaskSimpleNM::CanUseRagdoll = reinterpret_cast<decltype(CTaskSimpleNM::CanUseRagdoll)>(pattern.get_first(0));

        pattern = hook::pattern("8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74 ? 6A 00 6A 00 68 10 27 00 00 68 E8 03 00 00 8B C8 E8 ? ? ? ? C2 04 00");
        NaturalMotion::AllocateFromPoolInternal = reinterpret_cast<decltype(NaturalMotion::AllocateFromPoolInternal)>(
            injector::GetBranchDestination(pattern.get_first(6)).as_int());

        pattern = find_pattern("56 FF 74 24 0C 8B F1 FF 74 24 0C E8 ? ? ? ? FF 74 24 10 8D 4E 60 C7 06 ? ? ? ? 66 C7 46 40 00 00 E8 ? ? ? ? 8B 44 24 14 89 86 E0 00 00 00",
            "8B 44 24 08 56 8B F1 8B 4C 24 08 50 51 8B CE E8 ? ? ? ? 8B 54 24 10 32 C0 52 8D 4E 60");
        CTaskSimpleNMHighFall::Constructor = reinterpret_cast<decltype(CTaskSimpleNMHighFall::Constructor)>(pattern.get_first(0));

        // CTaskSimpleNMHighFall::StartBehaviour
        pattern = hook::pattern("81 EC C8 0C 00 00 A1 ? ? ? ? 33 C4 89 84 24 C4 0C 00 00 56 8B F1 57 8B 86 E0 00 00 00");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CTaskSimpleNMHighFall::ms_Parameters = *pattern.get_first<CTaskSimpleNMHighFall::Parameters*>(0x92);
            ART::MessageParams::Constructor = reinterpret_cast<decltype(ART::MessageParams::Constructor)>(
                injector::GetBranchDestination(pattern.get_first(0x61)).as_int());
            ART::MessageParams::addBool = reinterpret_cast<decltype(ART::MessageParams::addBool)>(
                injector::GetBranchDestination(pattern.get_first(0x72)).as_int());
            ART::MessageParams::addFloat = reinterpret_cast<decltype(ART::MessageParams::addFloat)>(
                injector::GetBranchDestination(pattern.get_first(0xAB)).as_int());
            rage::fragInstNM::PostARTMessage = reinterpret_cast<decltype(rage::fragInstNM::PostARTMessage)>(
                injector::GetBranchDestination(pattern.get_first(0x30F)).as_int());
            ART::MessageParams::Destructor = reinterpret_cast<decltype(ART::MessageParams::Destructor)>(
                injector::GetBranchDestination(pattern.get_first(0x318)).as_int());
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("8B 86 E0 00 00 00 8B 0D ? ? ? ? C1 E0 06 D9 80 ? ? ? ?");
            CTaskSimpleNMHighFall::ms_Parameters = *pattern.get_first<CTaskSimpleNMHighFall::Parameters*>(17);
            pattern = hook::pattern("56 68 C0 0C 00 00 8B F1 6A 00 56 C7 86 C0 0C 00 00 00 00 00 00");
            ART::MessageParams::Constructor = reinterpret_cast<decltype(ART::MessageParams::Constructor)>(pattern.get_first(0));
            pattern = hook::pattern("56 8B F1 8B 96 C0 0C 00 00 83 FA 30 7D 7A");
            ART::MessageParams::addBool = reinterpret_cast<decltype(ART::MessageParams::addBool)>(pattern.get_first(0));
            pattern = hook::pattern("56 8B F1 8B 96 C0 0C 00 00 83 FA 30 7D 7E");
            ART::MessageParams::addFloat = reinterpret_cast<decltype(ART::MessageParams::addFloat)>(pattern.get_first(0));
            pattern = hook::pattern("A1 ? ? ? ? 53 8B 5C 24 0C 55 8B 6C 24 0C 57 8B F9 8B 08 8B 41 0C");
            rage::fragInstNM::PostARTMessage = reinterpret_cast<decltype(rage::fragInstNM::PostARTMessage)>(pattern.get_first(0));
            pattern = hook::pattern("C7 81 C0 0C 00 00 00 00 00 00 C3");
            ART::MessageParams::Destructor = reinterpret_cast<decltype(ART::MessageParams::Destructor)>(pattern.get_first(0));
        }

        pattern = find_pattern("81 EC E4 0C 00 00 A1 ? ? ? ? 33 C4 89 84 24 E0 0C 00 00 53 8B 9C 24 F0 0C 00 00 56 8B B4 24 F0 0C 00 00 32 C0 57 8B BC 24 00 0D 00 00",
            "81 EC E0 0C 00 00 A1 ? ? ? ? 33 C4 89 84 24 DC 0C 00 00 53 56 8B B4 24 EC 0C 00 00");
        NaturalMotion::PostNMTaskInternal = reinterpret_cast<decltype(NaturalMotion::PostNMTaskInternal)>(pattern.get_first(0));

        pattern = find_pattern("57 8B F9 8B 87 B4 07 00 00 85 C0 74 ? 83 78 64 00 74 ? F3 0F 10 48 44", "56 8B F1 8B 86 C4 07 00 00 85 C0 74 ? 83 78 64 00");
        NaturalMotion::GetRagdollComponentMatrixInternal = reinterpret_cast<decltype(NaturalMotion::GetRagdollComponentMatrixInternal)>(pattern.get_first(0));
        NaturalMotion::FragInstNMOffset = *pattern.get_first<int32_t>(5);

        pattern = find_pattern("8B C1 56 8B 70 ? 85 F6", "8B 41 ? 85 C0 74 ? 8B 80 ? ? ? ? 85 C0 74 ? 8B 51");
        CWeaponData::getWeaponData = (decltype(CWeaponData::getWeaponData))pattern.get_first(0);

        pattern = find_pattern("8B 44 24 ? 83 F8 ? 7D ? 69 C0");
        CWeapon::getWeaponByType = (decltype(CWeapon::getWeaponByType))pattern.get_first(0);

        pattern = find_pattern("8B 44 24 ? 83 F8 ? 0F 87 ? ? ? ? FF 24 85 ? ? ? ? 8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 0F 84 ? ? ? ? 8B C8 E8", "8B 44 24 ? 83 F8 ? 0F 87 ? ? ? ? FF 24 85 ? ? ? ? 8B 0D ? ? ? ? E8 ? ? ? ? 85 C0 74");
        static auto CreateCamHook = safetyhook::create_mid(pattern.get_first(0), [](SafetyHookContext& regs)
        {
            nCurrentCamera = eCamMode(*(int32_t*)(regs.esp + 0xC));
            if (nCurrentCamera == CAM_FPS_WEAPON)
            {
                bInSniperScope = true;
            }
            else
            {
                bInSniperScope = false;
            }
        });

        pattern = find_pattern("8B 15 ? ? ? ? 5E 85 D2 74 ? 8B 03", "8B 15 ? ? ? ? 53 66 8B 1D ? ? ? ? 33 FF 66 3B DD");
        rage::scrThread::sm_Threads = *pattern.get_first<decltype(rage::scrThread::sm_Threads)>(2);

        pattern = find_pattern("8B 35 ? ? ? ? 8B 47 ? FF 77", "89 3D ? ? ? ? E8 ? ? ? ? 83 7D");
        rage::scrThread::s_CurrentThread = *pattern.get_first<decltype(rage::scrThread::s_CurrentThread)>(2);

        pattern = find_pattern("E8 ? ? ? ? 8B 10 8B C8 FF 62", "E8 ? ? ? ? 8B 10 8B C8 8B 42 ? FF E0");
        rage::scrThread::GetActiveThread = (decltype(rage::scrThread::GetActiveThread))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = find_pattern("8B 54 24 ? 85 D2 75 ? 33 C0", "56 8B 74 24 ? 33 C0 85 F6");
        rage::scrThread::GetThread = (decltype(rage::scrThread::GetThread))pattern.get_first(0);

        pattern = find_pattern("FF 74 24 ? FF 74 24 ? E8 ? ? ? ? 84 C0 75 ? 6A ? FF 74 24 ? 68", "8B 44 24 ? 56 8B 74 24 ? 50 56 E8 ? ? ? ? 84 C0");
        rage::scrThread::RegisterCommand = (decltype(rage::scrThread::RegisterCommand))pattern.get_first(0);

        pattern = find_pattern("E8 ? ? ? ? E9 ? ? ? ? 80 BC 3B", "E8 ? ? ? ? D9 45 ? F3 0F 10 05 ? ? ? ? F3 0F 2A 4D");
        rage::scrThread::shGetActiveThread = safetyhook::create_inline(injector::GetBranchDestination(pattern.get_first()).as_int(), rage::scrThread::GetActiveThreadHook);

        pattern = find_pattern("B9 ? ? ? ? E8 ? ? ? ? 84 C0 74 ? C6 86", "B9 ? ? ? ? E8 ? ? ? ? 84 C0 74 ? C6 86");
        KeyboardBuffer = *pattern.get_first<void**>(1);
        pIsKeyboardKeyPressed = (decltype(pIsKeyboardKeyPressed))injector::GetBranchDestination(pattern.get_first(5)).as_int();

        pattern = find_pattern("E8 ? ? ? ? F3 0F 10 B7 ? ? ? ? F3 0F 10 BF ? ? ? ? F3 0F 10 AF ? ? ? ? F3 0F 10 97", "E8 ? ? ? ? F3 0F 10 A6 ? ? ? ? F3 0F 10 6B");
        CPhysical::GetLocalSpeed = (decltype(CPhysical::GetLocalSpeed))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = find_pattern("E8 ? ? ? ? F3 0F 10 40 ? F3 0F 10 48 ? 8B 08 F3 0F 11 87 ? ? ? ? F3 0F 10 45", "E8 ? ? ? ? D9 00 F3 0F 10 40 ? F3 0F 10 48 ? D9 9E ? ? ? ? F3 0F 11 86 ? ? ? ? F3 0F 10 5D");
        CPhysical::GetTurnSpeed = (decltype(CPhysical::GetTurnSpeed))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = hook::pattern("E8 ? ? ? ? E8 ? ? ? ? 8B 35 ? ? ? ? 85 F6 74 ? 8B 0E");
        CPhysics::ScanForBuildings = (decltype(CPhysics::ScanForBuildings))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = hook::pattern("E8 ? ? ? ? 8B 35 ? ? ? ? 85 F6 74 ? 8B 0E");
        CPhysics::UpdateRequestList = (decltype(CPhysics::UpdateRequestList))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = hook::pattern("8B 35 ? ? ? ? 85 F6 74 ? 8B 0E");
        CWorld::ms_listProcessControlPtrs = *pattern.get_first<int*>(2);

        pattern = find_pattern("E8 ? ? ? ? A1 ? ? ? ? F3 0F 10 0D ? ? ? ? 66 0F 6E C0 0F 5B C0", "E8 ? ? ? ? A1 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 2A C8");
        CPhysics::ResetNumPoolGameCollisions = (decltype(CPhysics::ResetNumPoolGameCollisions))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = find_pattern("A1 ? ? ? ? F3 0F 10 0D ? ? ? ? 66 0F 6E C0 0F 5B C0", "A1 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 2A C8 33 F6");
        CPhysics::ms_NumTimeSlices = *pattern.get_first<int*>(1);

        pattern = hook::pattern("E8 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 59 44 24 ? 83 C4 ? F3 0F 11 04 24 E8");
        CPhysics::PreSimUpdate = (decltype(CPhysics::PreSimUpdate))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = hook::pattern("E8 ? ? ? ? E8 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 59 44 24");
        CPhysics::SimUpdate = (decltype(CPhysics::SimUpdate))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = hook::pattern("E8 ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 59 44 24 ? F3 0F 11 04 24");
        CPhysics::IterateOverManifolds = (decltype(CPhysics::IterateOverManifolds))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = find_pattern("E8 ? ? ? ? F3 0F 10 4C 24 ? 46", "E8 ? ? ? ? 83 C6 ? 83 C4 ? 3B 35 ? ? ? ? 7C ? 5E");
        CPhysics::PostSimUpdate = (decltype(CPhysics::PostSimUpdate))injector::GetBranchDestination(pattern.get_first(0)).as_int();

        pattern = find_pattern("E8 ? ? ? ? 84 C0 74 ? F3 0F 10 86 ? ? ? ? F3 0F 58 05", "E8 ? ? ? ? 50 56 E8 ? ? ? ? 83 C4 ? E8");
        CCamera::isScreenFadedOut = (decltype(CCamera::isScreenFadedOut))injector::GetBranchDestination(pattern.get_first()).as_int();

        pattern = hook::pattern("C7 05 ? ? ? ? ? ? ? ? 0F 85 ? ? ? ? 6A ? 6A");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CTreeImposters::ms_windAng = *pattern.get_first<float*>(2);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("F3 0F 11 05 ? ? ? ? 0F 85");
            CTreeImposters::ms_windAng = *pattern.get_first<float*>(4);
        }

        pattern = find_pattern("C6 05 ? ? ? ? ? C6 05 ? ? ? ? ? C7 05 ? ? ? ? ? ? ? ? 8B 01", "88 1D ? ? ? ? 88 1D ? ? ? ? 89 1D ? ? ? ? 8B 11");
        CPhoneMgr::bDisplayMobile = *pattern.get_first<bool*>(2);

        pattern = hook::pattern("E8 ? ? ? ? 8B 48 ? 69 C9");
        game_rand = *pattern.get_first<int(__cdecl)()>(0);

        EntityLights::Init();

        // Read the mask before the shadow cut hook replaces this test in CEntity::ProcessLightsForEntity.
        auto processLights = (uint8_t*)EntityLights::CEntity__ProcessLightsForEntity;
        CRenderer::ms_canPreRender = *(uint32_t**)(processLights + (EntityLights::legacy ? 0x4A : 0x49));

        pattern = find_pattern("83 3D ? ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 59 C1", "83 3D ? ? ? ? ? F3 0F 10 05 ? ? ? ? F3 0F 59 05");
        CReplayMgr::dword_11F7060 = *pattern.get_first<uint32_t*>(2);

        pattern = find_pattern("A1 ? ? ? ? 3B 05 ? ? ? ? 75 ? 83 3D ? ? ? ? ? 75 ? A1", "A1 ? ? ? ? 3B 05 ? ? ? ? 75 ? 83 3D ? ? ? ? ? 75 ? 8B 0D ? ? ? ? DB 05");
        CReplayMgr::dword_12088B4 = *pattern.get_first<HANDLE*>(1);

        pattern = find_pattern("83 3D ? ? ? ? ? 75 ? A1 ? ? ? ? 66 0F 6E C0", "83 3D ? ? ? ? ? 75 ? 8B 0D ? ? ? ? DB 05");
        CReplayMgr::dword_1037720 = *pattern.get_first<uint32_t*>(2);

        pattern = hook::pattern("A1 ? ? ? ? 66 0F 6E C0 F3 0F E6 C0 C1 E8 ? F2 0F 58 04 C5 ? ? ? ? 66 0F 5A C0 F3 0F 59 05 ? ? ? ? F3 0F 59 C1");
        if (!pattern.empty()) // 1.2.0.32, 1.2.0.43, 1.2.0.59
        {
            CReplayMgr::dword_11F704C = *pattern.get_first<uint32_t*>(1);
        }
        else // 1.0.7.0, 1.0.8.0, 1.1.2.0, 1.1.3.0
        {
            pattern = hook::pattern("8B 0D ? ? ? ? DB 05 ? ? ? ? 85 C9 7D ? D8 05 ? ? ? ? D8 0D");
            CReplayMgr::dword_11F704C = *pattern.get_first<uint32_t*>(2);
        }

        pattern = hook::pattern("83 3D ? ? ? ? ? 53 56 57 75 ? E8 ? ? ? ? 84 C0");
        CGameLogic::GameState = *pattern.get_first<int32_t*>(2);

        pattern = find_pattern("E8 ? ? ? ? 25 ? ? ? ? 66 0F 6E C8 8B 44 24", "E8 ? ? ? ? 8B 4C 24 ? 25 ? ? ? ? F3 0F 2A C0");
        CRandom::GetRandomNumberInRange = pattern.get_first<int(__cdecl)(int, int)>(0);

        pattern = find_pattern("80 3D ? ? ? ? ? 74 ? 8B 8F ? ? ? ? 85 C9", "80 3D ? ? ? ? ? 74 ? 83 BE ? ? ? ? ? 74");
        CTaskSimpleMovePlayer::ms_bDefaultNoSprintingInInteriors = *pattern.get_first<bool*>(2);
      
        pattern = hook::pattern("83 3D ? ? ? ? ? 75 ? 83 F8 ? 75 ? F3 0F 10 05 ? ? ? ? EB");
        CCutsceneManager::ms_State = *pattern.get_first<uint32_t*>(2);

        pattern = find_pattern("0F B6 81 ? ? ? ? 40", "0F B6 91 ? ? ? ? 83 C2");
        audCutsceneAudioEntity::GetPlayTimeMs = (decltype(audCutsceneAudioEntity::GetPlayTimeMs))pattern.get_first(0);

        pattern = find_pattern("F3 0F 5C 05 ? ? ? ? 0F 2F D0 76 ? 5F", "F3 0F 5C 05 ? ? ? ? 0F 2F E8 76 ? F3 0F 11 2F");
        CCutsceneManager::ms_fTimePassedSinceLastAudioStart = *pattern.get_first<float*>(4);

        pattern = find_pattern("B9 ? ? ? ? A3 ? ? ? ? C6 05 ? ? ? ? ? C6 05", "B9 ? ? ? ? A3 ? ? ? ? 88 1D");
        CStreamingEngine::ms_info = *pattern.get_first<CStreamingInfoManager*>(1);

        pattern = find_pattern("55 8B EC 83 E4 ? 83 EC ? 80 3D ? ? ? ? ? 56 57 74 ? 8D 45 ? 50 8D 45 ? 50 8D 45 ? 50 8D 45 ? 50 8D 45", "55 8B EC 83 E4 ? 83 EC ? 53 56 57 33 FF 80 3D");
        CRenderer::AddToDrawListEntityListShadow = (decltype(CRenderer::AddToDrawListEntityListShadow))pattern.get_first(0);
    }
} Common;
