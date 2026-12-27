// Put Out Those Embers: burnt rubble and fire craters go cold a few days after the player leaves the place.
// No model is swapped. In a place that has gone cold, the copies of the game's own models lose their glow (the emissive
// multiple of their glow-mapped shapes) and their flames, smoke, sparks and heat haze, which are separate shapes.
// Red-hot rocks are solid shapes painted by a colour ramp, which runs from charcoal to white-hot: they go to its cold end.
// Only the fire's sound is a separate object, and that one is disabled.

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <spdlog/sinks/basic_file_sink.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <Windows.h>

SKSEPluginInfo(
	.Version = REL::Version{ 1, 0, 1, 0 },
	.Name = "PutOutThoseEmbers",
	.Author = "A.V.G.V.S",
	.RuntimeCompatibility = SKSE::VersionIndependence::AddressLibrary);

namespace
{
	// ---------- Settings: Data\SKSE\Plugins\PutOutThoseEmbers.ini ----------
	struct Settings
	{
		float                    days = 3.0f;
		std::vector<std::string> models;
		std::vector<std::string> sounds;
		std::vector<std::string> keepLit;
		std::vector<std::string> smoke;
		std::uint32_t            switchKey = 0;
		bool                     log = true;
	} settings;

	std::string Lower(std::string a_text)
	{
		std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) {
			return c == '/' ? '\\' : static_cast<char>(std::tolower(c));
		});
		return a_text;
	}

	std::vector<std::string> Split(const std::string& a_list)
	{
		std::vector<std::string> result;
		std::size_t              start = 0;
		while (start < a_list.size()) {
			const auto end = (std::min)(a_list.find(',', start), a_list.size());
			auto       entry = a_list.substr(start, end - start);
			start = end + 1;
			entry.erase(0, entry.find_first_not_of(" \t"));
			entry.erase(entry.find_last_not_of(" \t") + 1);
			if (!entry.empty()) {
				result.push_back(std::move(entry));
			}
		}
		return result;
	}

	constexpr auto kDefaultModels =
		"clutter\\helgen\\burnt,dlc2firecrater,dlc2fxflamingrockdebris,dlc2scatteredembers,dlc2fxsmokingplant,"
		"treepineforestbroken04_smoking,dlc2treepineforestlogsm01smoking,dlc2treepineforestlogsm01flaming,dlc2fxcharredbush";
	// The last three are the thin smoke of the Hall of the Vigilant. One shared effect draws it, so hiding its model is not enough.
	constexpr auto kDefaultSounds =
		"Dragonborn.esm|01F161,Dragonborn.esm|01DEEB,Dragonborn.esm|01DEEC,"
		"Dawnguard.esm|015777,Dawnguard.esm|015778,Dawnguard.esm|015779";

	constexpr auto kDefaultKeepLit =
		"Skyrim.esm|0FE592,Skyrim.esm|0FE591,Skyrim.esm|0FE590,Skyrim.esm|0FE589,Skyrim.esm|0FE5FD,"
		"Skyrim.esm|0FE5FE,Skyrim.esm|0FE5FF,Skyrim.esm|0FE600,Skyrim.esm|0FE601,Skyrim.esm|0FE652,"
		"Skyrim.esm|0FE653,Skyrim.esm|0FDFD7,Skyrim.esm|0FDF57,Skyrim.esm|0FDF59,Skyrim.esm|0FDF5A,"
		"Skyrim.esm|0FDF5B,Skyrim.esm|0FDF5C,Skyrim.esm|0B589B,Skyrim.esm|0B589A,Skyrim.esm|0B5899,"
		"Skyrim.esm|0B5898,Skyrim.esm|0B5897,Skyrim.esm|0B5896,Skyrim.esm|0D7FDD,Skyrim.esm|0F1C42,"
		"Skyrim.esm|0F1C41,Skyrim.esm|0F1C40,Skyrim.esm|0F1C3F,Dragonborn.esm|025B85";

	// The smoke of the Hall of the Vigilant, with the small flames at its foot. Chimneys elsewhere use the same models.
	constexpr auto kDefaultSmoke =
		"Dawnguard.esm|006880,Dawnguard.esm|006881,Dawnguard.esm|006882,Dawnguard.esm|006883,Dawnguard.esm|006884,"
		"Dawnguard.esm|014E7C,Dawnguard.esm|014E7D,Dawnguard.esm|014E7E,Dawnguard.esm|014E7F,Dawnguard.esm|014E80";

	void LoadSettings()
	{
		constexpr auto path = "Data\\SKSE\\Plugins\\PutOutThoseEmbers.ini";
		char           buffer[2048]{};
		GetPrivateProfileStringA("General", "fDaysUntilCold", "3.0", buffer, sizeof(buffer), path);
		settings.days = (std::max)(0.0f, std::strtof(buffer, nullptr));
		settings.switchKey = GetPrivateProfileIntA("General", "iSwitchKey", 0, path);
		settings.log = GetPrivateProfileIntA("General", "bLog", 1, path) != 0;
		GetPrivateProfileStringA("General", "sModels", kDefaultModels, buffer, sizeof(buffer), path);
		settings.models = Split(Lower(buffer));
		GetPrivateProfileStringA("General", "sSounds", kDefaultSounds, buffer, sizeof(buffer), path);
		settings.sounds = Split(buffer);
		GetPrivateProfileStringA("General", "sKeepLit", kDefaultKeepLit, buffer, sizeof(buffer), path);
		settings.keepLit = Split(buffer);
		GetPrivateProfileStringA("General", "sSmoke", kDefaultSmoke, buffer, sizeof(buffer), path);
		settings.smoke = Split(buffer);
		SKSE::log::info("Settings: cold after {} days, {} model filters", settings.days, settings.models.size());
	}

	void SetUpLog()
	{
		auto dir = SKSE::log::log_directory();
		if (!dir) {
			return;
		}
		auto file = *dir / "PutOutThoseEmbers.log";
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(file.string(), true);
		auto log = std::make_shared<spdlog::logger>("log", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S] %v");
	}

	// ---------- State. Models are cloned on loading threads, so all of it is behind one lock ----------
	// A location or an interior: its form. Open country without a location: worldspace << 32 | x << 16 | y.
	using PlaceKey = std::uint64_t;

	struct Place
	{
		float lastSeen = 0.0f;  // game days
		bool  cold = false;

		std::vector<RE::FormID> loaded;  // embers of this place around the player now. Not saved.
	};

	std::mutex                                         lock;
	std::unordered_set<RE::FormID>                     emberBases;  // filled once, before any save loads
	std::unordered_set<RE::FormID>                     fireSounds;  // sound forms, or single placed sounds
	std::unordered_set<RE::FormID>                     keepLit;     // single placed embers, or kinds of them. Also filled once
	std::unordered_set<RE::FormID>                     smoke;       // single placed smoke and flames. Also filled once
	std::unordered_set<RE::FormID>                     hiddenSmoke;
	std::unordered_map<PlaceKey, Place>                places;
	std::unordered_map<RE::FormID, std::vector<float>> glow;  // base -> the original multiple of each glowing shape

	struct Paint
	{
		RE::NiColorA color;
		float        scale = 1.0f;
	};
	std::unordered_map<RE::FormID, std::vector<Paint>> rocks;  // base -> the original paint of each red-hot rock
	std::atomic_bool                                   loadingSave{ false };

	// The switch key shows every ember as burning or as cold, for pictures. What is known about the places stays as it is.
	enum class Preview
	{
		kOff,
		kBurning,
		kCold
	};
	std::atomic<Preview>           preview{ Preview::kOff };
	std::unordered_set<RE::FormID> silenced;  // what RefreshSound disabled in this session

	bool Shown(bool a_cold)
	{
		const auto now = preview.load();
		return now == Preview::kOff ? a_cold : now == Preview::kCold;
	}

	bool IsEmber(const RE::TESObjectREFR* a_ref)
	{
		const auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
		return base && (emberBases.contains(base->GetFormID()) || smoke.contains(a_ref->GetFormID()));
	}

	// Burnt wood in a lit fireplace or campfire: someone keeps that fire going, so it never goes cold and is no visit.
	bool StaysLit(const RE::TESObjectREFR* a_ref)
	{
		const auto base = a_ref->GetBaseObject();
		return keepLit.contains(a_ref->GetFormID()) || (base && keepLit.contains(base->GetFormID()));
	}

	bool IsFireSound(const RE::TESObjectREFR* a_ref)
	{
		const auto base = a_ref ? a_ref->GetBaseObject() : nullptr;
		return base && base->Is(RE::FormType::Sound) &&
		       (fireSounds.contains(base->GetFormID()) || fireSounds.contains(a_ref->GetFormID()));
	}

	PlaceKey CellKey(RE::FormID a_world, std::int32_t a_x, std::int32_t a_y)
	{
		return static_cast<PlaceKey>(a_world) << 32 | static_cast<PlaceKey>(static_cast<std::uint16_t>(a_x)) << 16 | static_cast<std::uint16_t>(a_y);
	}

	// The whole of Helgen is one place, so that all of it goes cold together. A hold is too big to be one.
	// Open country has no location: there, a cell belongs with a known place up to two cells away.
	// 0 = none. Call with the lock held.
	PlaceKey PlaceOf(const RE::TESObjectREFR* a_ref)
	{
		const auto cell = a_ref->GetParentCell();
		if (!cell) {
			return 0;
		}
		const auto location = cell->GetLocation();
		if (location && !location->HasKeywordString("LocTypeHold")) {
			return location->GetFormID();
		}
		const auto world = cell->IsInteriorCell() ? nullptr : cell->GetRuntimeData().worldSpace;
		if (!world) {
			return cell->GetFormID();
		}
		const auto position = a_ref->GetPosition();
		const auto x = static_cast<std::int32_t>(std::floor(position.x / 4096.0f));
		const auto y = static_cast<std::int32_t>(std::floor(position.y / 4096.0f));
		for (std::int32_t distance = 0; distance <= 2; ++distance) {
			for (auto dx = -distance; dx <= distance; ++dx) {
				for (auto dy = -distance; dy <= distance; ++dy) {
					if ((std::max)(std::abs(dx), std::abs(dy)) != distance) {
						continue;
					}
					if (const auto key = CellKey(world->GetFormID(), x + dx, y + dy); places.contains(key)) {
						return key;
					}
				}
			}
		}
		return CellKey(world->GetFormID(), x, y);
	}

	std::string NameOf(PlaceKey a_key)
	{
		const auto world = static_cast<RE::FormID>(a_key >> 32);
		const auto id = world ? world : static_cast<RE::FormID>(a_key);
		const auto form = RE::TESForm::LookupByID(id);
		const auto name = form ? form->GetName() : nullptr;
		auto       text = fmt::format("{} [{:08X}]", name && *name ? name : "unnamed", id);
		if (world) {
			text += fmt::format(" cell {}, {}", static_cast<std::int16_t>(a_key >> 16), static_cast<std::int16_t>(a_key));
		}
		return text;
	}

	// Is the player still here, going by the embers other than this one? Forgets those that are gone.
	bool StillHere(Place& a_place, RE::FormID a_except)
	{
		std::erase_if(a_place.loaded, [&](RE::FormID a_id) {
			const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id);
			return a_id == a_except || !ref || !ref->Is3DLoaded();
		});
		return !a_place.loaded.empty();
	}

	// Is this ember's place cold? Also notes that the player is here now. Call with the lock held.
	// Embers never go out in front of the player: only a place they come back to can have gone cold.
	bool Visit(PlaceKey a_place, const RE::TESObjectREFR* a_ref)
	{
		if (settings.days <= 0.0f) {
			return true;
		}
		const auto calendar = RE::Calendar::GetSingleton();
		if (!calendar) {
			return false;
		}
		const auto now = calendar->GetCurrentGameTime();
		const auto [it, isNew] = places.try_emplace(a_place, Place{ now, false, {} });
		auto& place = it->second;
		if (isNew) {
			if (settings.log) {
				SKSE::log::info("Day {:.2f}: {} is burning, first visit", now, NameOf(a_place));
			}
		} else if (!place.cold && now - place.lastSeen >= settings.days && !StillHere(place, a_ref->GetFormID())) {
			place.cold = true;
			if (settings.log) {
				SKSE::log::info("Day {:.2f}: {} has gone cold, last seen on day {:.2f}", now, NameOf(a_place), place.lastSeen);
			}
		}
		place.lastSeen = now;
		if (!place.cold && std::ranges::find(place.loaded, a_ref->GetFormID()) == place.loaded.end()) {
			place.loaded.push_back(a_ref->GetFormID());
		}
		return place.cold;
	}

	void Animate(RE::BSShaderProperty* a_shader, bool a_run)
	{
		for (auto controller = a_shader->controllers.get(); controller; controller = controller->GetNext()) {
			if (a_run) {
				controller->Start(0.0f);
			} else {
				controller->Stop();  // or it would light it up again
			}
		}
	}

	// Flames, smoke and sparks are transparent effect shapes; heat haze is a refracting one.
	bool IsFireShape(RE::NiProperty* a_property, bool a_solid)
	{
		if (netimmerse_cast<RE::BSEffectShaderProperty*>(a_property)) {
			return !a_solid;
		}
		const auto shader = netimmerse_cast<RE::BSLightingShaderProperty*>(a_property);
		return shader && shader->flags.any(RE::BSShaderProperty::EShaderPropertyFlag::kRefraction);
	}

	// Where a red-hot rock is on its colour ramp is the red of its base colour. The first rows are charcoal grey.
	constexpr float kColdRow = 0.02f;
	constexpr float kColdBrightness = 0.6f;  // these shapes light themselves, so not too bright for the night

	// Call with the lock held.
	void SetFire(RE::FormID a_base, RE::NiAVObject* a_model, bool a_cold)
	{
		if (!a_model) {
			return;
		}
		auto&       original = glow[a_base];
		auto&       rock = rocks[a_base];
		std::size_t index = 0;
		std::size_t rockIndex = 0;
		RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_shape) {
			const auto& properties = a_shape->GetGeometryRuntimeData().properties;
			const auto  property = properties[RE::BSGeometry::States::kEffect].get();
			const bool  solid = !properties[RE::BSGeometry::States::kProperty];  // no transparency settings
			if (!property) {
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			if (IsFireShape(property, solid)) {
				if (a_shape->GetAppCulled() != a_cold) {
					a_shape->SetAppCulled(a_cold);
				}
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			if (const auto hot = netimmerse_cast<RE::BSEffectShaderProperty*>(property)) {
				if (!hot->material) {
					return RE::BSVisit::BSVisitControl::kContinue;
				}
				const auto material = static_cast<RE::BSEffectShaderMaterial*>(hot->material);
				if (rockIndex == rock.size()) {
					rock.push_back({ material->baseColor, material->baseColorScale });
					if (settings.log) {
						SKSE::log::info("  model of {:08X}, red-hot rock {}: {}", a_base, rockIndex, a_shape->name.c_str());
					}
				}
				const auto& paint = rock[rockIndex];
				if (a_cold) {
					Animate(hot, false);
					material->baseColor.red = kColdRow;
					material->baseColorScale = paint.scale * kColdBrightness;
				} else if (material->baseColor.red == kColdRow) {
					material->baseColor.red = paint.color.red;
					material->baseColorScale = paint.scale;
					Animate(hot, true);
				}
				++rockIndex;
				return RE::BSVisit::BSVisitControl::kContinue;
			}
			const auto shader = netimmerse_cast<RE::BSLightingShaderProperty*>(property);
			if (shader && shader->material && shader->material->GetFeature() == RE::BSShaderMaterial::Feature::kGlowMap) {
				if (index == original.size()) {
					original.push_back(shader->emissiveMult);
					if (settings.log) {
						SKSE::log::info("  model of {:08X}, glowing shape {}: {}", a_base, index, shader->emissiveMult);
					}
				}
				if (a_cold) {
					Animate(shader, false);
					shader->emissiveMult = 0.0f;
				} else if (shader->emissiveMult == 0.0f && original[index] != 0.0f) {
					shader->emissiveMult = original[index];
					Animate(shader, true);
				}
				++index;
			}
			return RE::BSVisit::BSVisitControl::kContinue;
		});
	}

	// Smoke is hidden whole, and only shown again if it was hidden here. Call with the lock held.
	void SetSmoke(RE::FormID a_ref, RE::NiAVObject* a_model, bool a_cold)
	{
		if (!a_model || (a_cold ? !hiddenSmoke.insert(a_ref).second && a_model->GetAppCulled() : hiddenSmoke.erase(a_ref) == 0)) {
			return;
		}
		a_model->SetAppCulled(a_cold);
		RE::BSVisit::TraverseScenegraphGeometries(a_model, [&](RE::BSGeometry* a_shape) {
			a_shape->SetAppCulled(a_cold);
			return RE::BSVisit::BSVisitControl::kContinue;
		});
	}

	// Call with the lock held.
	void Show(const RE::TESObjectREFR* a_ref, RE::FormID a_base, RE::NiAVObject* a_model, bool a_cold)
	{
		if (smoke.contains(a_ref->GetFormID())) {
			SetSmoke(a_ref->GetFormID(), a_model, a_cold);
		} else {
			SetFire(a_base, a_model, a_cold);
		}
	}

	// ---------- When a model is made for an object in the world ----------
	template <class T>  // the class whose table is hooked. Only the start all kinds share, TESBoundObject, is used here.
	struct Clone3D
	{
		static RE::NiAVObject* thunk(RE::TESBoundObject* a_this, RE::TESObjectREFR* a_ref, bool a_arg3)
		{
			const auto model = func(a_this, a_ref, a_arg3);
			if (model && a_ref && !loadingSave && (emberBases.contains(a_this->GetFormID()) || smoke.contains(a_ref->GetFormID()))) {
				const std::scoped_lock guard{ lock };
				if (StaysLit(a_ref)) {
					SetFire(a_this->GetFormID(), model, false);
				} else if (const auto place = PlaceOf(a_ref)) {
					Show(a_ref, a_this->GetFormID(), model, Shown(Visit(place, a_ref)));
				}
			}
			return model;
		}
		static inline REL::Relocation<decltype(thunk)> func;

		static void Install(std::size_t a_table)
		{
			REL::Relocation<std::uintptr_t> vtable{ T::VTABLE[a_table] };
			func = vtable.write_vfunc(0x40, thunk);
		}
	};

	// ---------- When objects come into or go out of the loaded area ----------
	// A sound goes silent with its place, but never counts as a visit by itself.
	void RefreshSound(RE::TESObjectREFR* a_ref)
	{
		bool cold = settings.days <= 0.0f;
		if (!cold) {
			const std::scoped_lock guard{ lock };
			const auto             calendar = RE::Calendar::GetSingleton();
			const auto             it = places.find(PlaceOf(a_ref));
			// It may come in before the first ember of its place, so the days are checked here too.
			cold = calendar && it != places.end() &&
			       (it->second.cold || (calendar->GetCurrentGameTime() - it->second.lastSeen >= settings.days && !StillHere(it->second, 0)));
		}
		cold = Shown(cold);
		if (cold && !a_ref->IsDisabled()) {
			{
				const std::scoped_lock guard{ lock };
				silenced.insert(a_ref->GetFormID());
			}
			SKSE::GetTaskInterface()->AddTask([handle = a_ref->GetHandle()] {
				if (const auto ref = handle.get()) {
					ref->Disable();
				}
			});
			if (settings.log) {
				SKSE::log::info("  sound or thin smoke {:08X} goes out", a_ref->GetFormID());
			}
		}
	}

	void Refresh(RE::TESObjectREFR* a_ref)
	{
		if (IsFireSound(a_ref)) {
			RefreshSound(a_ref);
			return;
		}
		if (!IsEmber(a_ref) || a_ref->IsDisabled()) {
			return;  // rubble that a quest has not burnt yet doesn't count as a visit
		}
		const std::scoped_lock guard{ lock };
		if (StaysLit(a_ref)) {
			SetFire(a_ref->GetBaseObject()->GetFormID(), a_ref->Get3D(), false);
		} else if (const auto place = PlaceOf(a_ref)) {
			Show(a_ref, a_ref->GetBaseObject()->GetFormID(), a_ref->Get3D(), Shown(Visit(place, a_ref)));
		}
	}

	class CellHandler : public RE::BSTEventSink<RE::TESCellAttachDetachEvent>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(const RE::TESCellAttachDetachEvent* a_event, RE::BSTEventSource<RE::TESCellAttachDetachEvent>*) override
		{
			const auto ref = a_event ? a_event->reference.get() : nullptr;
			if (!ref || loadingSave) {
				return RE::BSEventNotifyControl::kContinue;
			}
			if (a_event->attached) {
				Refresh(ref);
			} else if (IsEmber(ref) && !ref->IsDisabled() && !StaysLit(ref)) {
				// Leaving: the days are counted from here, however long the player stayed.
				const auto             calendar = RE::Calendar::GetSingleton();
				const std::scoped_lock guard{ lock };
				if (const auto it = places.find(PlaceOf(ref)); calendar && it != places.end()) {
					it->second.lastSeen = calendar->GetCurrentGameTime();
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// Not TES::ForEachReference: it reads TES::worldSpace where Skyrim 1.5.97 has it. On 1.6 that is 8 bytes further, and
	// what it finds there instead crashes the game. The cells come before that point and are in the same place on both.
	void ForEachLoadedEmber(const std::function<void(RE::TESObjectREFR*)>& a_function)
	{
		const auto tes = RE::TES::GetSingleton();
		if (!tes) {
			return;
		}
		const auto visit = [&](const RE::TESObjectCELL* a_cell) {
			a_cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
				if (IsEmber(a_ref) || IsFireSound(a_ref)) {
					a_function(a_ref);
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
		};
		if (tes->interiorCell) {
			visit(tes->interiorCell);
			return;
		}
		const auto length = tes->gridCells ? tes->gridCells->length : 0;
		for (std::uint32_t x = 0; x < length; ++x) {
			for (std::uint32_t y = 0; y < length; ++y) {
				if (const auto cell = tes->gridCells->GetCell(x, y); cell && cell->IsAttached()) {
					visit(cell);
				}
			}
		}
		// Persistent objects are kept in a cell of the world itself
		const auto player = RE::PlayerCharacter::GetSingleton();
		const auto world = player ? player->GetWorldspace() : nullptr;
		if (const auto cell = world ? world->GetSkyCell() : nullptr) {
			visit(cell);
		}
	}

	// ---------- The switch key ----------
	// On the main thread. The first press turns what is there now around: any ember still burning means cold comes next.
	void Switch()
	{
		if (loadingSave) {
			return;
		}
		auto next = preview == Preview::kCold ? Preview::kBurning : Preview::kCold;
		if (preview == Preview::kOff) {
			bool burning = false;
			ForEachLoadedEmber([&](RE::TESObjectREFR* a_ref) {
				if (!burning && settings.days > 0.0f && IsEmber(a_ref) && !a_ref->IsDisabled() && !StaysLit(a_ref)) {
					const std::scoped_lock guard{ lock };
					const auto             it = places.find(PlaceOf(a_ref));
					burning = it == places.end() || !it->second.cold;
				}
			});
			next = burning ? Preview::kCold : Preview::kBurning;
		}
		preview = next;
		if (next == Preview::kBurning) {
			std::unordered_set<RE::FormID> sounds;
			{
				const std::scoped_lock guard{ lock };
				sounds.swap(silenced);
			}
			for (const auto id : sounds) {
				if (const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id); ref && ref->IsDisabled()) {
					ref->Enable(false);
				}
			}
		}
		ForEachLoadedEmber(Refresh);
		SKSE::log::info("Switch key: everything {}", next == Preview::kCold ? "cold" : "burning");
	}

	class KeyHandler : public RE::BSTEventSink<RE::InputEvent*>
	{
	public:
		RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
		{
			const auto ui = RE::UI::GetSingleton();
			if (!a_events || !ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME)) {
				return RE::BSEventNotifyControl::kContinue;
			}
			for (auto event = *a_events; event; event = event->next) {
				const auto button = event->AsButtonEvent();
				if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == settings.switchKey && button->IsDown()) {
					SKSE::GetTaskInterface()->AddTask(Switch);
				}
			}
			return RE::BSEventNotifyControl::kContinue;
		}
	};

	// ---------- Saved with the game ----------
	// What RefreshSound disabled is written into the save as enabled, so nothing stays off if the mod is removed. SKSE
	// announces a save before the game writes its objects, and calls OnSave after. In between, only the mark changes:
	// nothing is seen or heard. After loading, what belongs to a cold place is disabled again as it comes in.
	std::vector<RE::FormID> lifted;  // marked as enabled for the save being written

	void LiftDisabled()  // call with the lock held
	{
		for (const auto id : silenced) {
			if (const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id); ref && ref->IsDisabled()) {
				ref->formFlags &= ~static_cast<std::uint32_t>(RE::TESObjectREFR::RecordFlags::kInitiallyDisabled);
				lifted.push_back(id);
			}
		}
	}

	void RestoreDisabled()  // call with the lock held
	{
		for (const auto id : lifted) {
			if (const auto ref = RE::TESForm::LookupByID<RE::TESObjectREFR>(id)) {
				ref->formFlags |= static_cast<std::uint32_t>(RE::TESObjectREFR::RecordFlags::kInitiallyDisabled);
			}
		}
		if (settings.log && !lifted.empty()) {
			SKSE::log::info("Game saved: {} sounds and thin smokes kept out of the save", lifted.size());
		}
		lifted.clear();
	}

	constexpr std::uint32_t kPluginID = 'POTE';
	constexpr std::uint32_t kRecord = 'PLAC';
	constexpr std::uint32_t kVersion = 2;

	void OnSave(SKSE::SerializationInterface* a_save)
	{
		const std::scoped_lock guard{ lock };
		RestoreDisabled();
		if (!a_save->OpenRecord(kRecord, kVersion)) {
			return;
		}
		if (const auto calendar = RE::Calendar::GetSingleton()) {
			for (auto& [key, place] : places) {
				if (StillHere(place, 0)) {
					place.lastSeen = calendar->GetCurrentGameTime();
				}
			}
		}
		a_save->WriteRecordData(static_cast<std::uint32_t>(places.size()));
		for (const auto& [key, place] : places) {
			a_save->WriteRecordData(key);
			a_save->WriteRecordData(place.lastSeen);
			a_save->WriteRecordData(static_cast<std::uint8_t>(place.cold));
		}
	}

	void OnRevert(SKSE::SerializationInterface*)
	{
		preview = Preview::kOff;
		const std::scoped_lock guard{ lock };
		places.clear();
		silenced.clear();
		lifted.clear();
	}

	void OnLoad(SKSE::SerializationInterface* a_save)
	{
		const std::scoped_lock guard{ lock };
		places.clear();
		std::uint32_t type = 0;
		std::uint32_t version = 0;
		std::uint32_t length = 0;
		while (a_save->GetNextRecordInfo(type, version, length)) {
			if (type != kRecord || version != kVersion) {
				continue;
			}
			std::uint32_t count = 0;
			a_save->ReadRecordData(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				PlaceKey     key = 0;
				RE::FormID   form = 0;
				Place        place;
				std::uint8_t cold = 0;
				if (!a_save->ReadRecordData(key) || !a_save->ReadRecordData(place.lastSeen) || !a_save->ReadRecordData(cold)) {
					break;
				}
				place.cold = cold != 0;
				// The load order may have changed since. The form is in the upper half for open country.
				const bool country = (key >> 32) != 0;
				if (a_save->ResolveFormID(static_cast<RE::FormID>(country ? key >> 32 : key), form)) {
					places[country ? static_cast<PlaceKey>(form) << 32 | (key & 0xFFFFFFFF) : form] = place;
				}
			}
		}
		SKSE::log::info("Save loaded: {} places known", places.size());
	}

	// ---------- Start ----------
	// The lists hold TESForm pointers. A movable static has other parts in front of its TESForm, so its pointers must
	// not be read as BGSMovableStatic, which is what GetFormArray<BGSMovableStatic>() would do.
	void IndexModels(RE::TESDataHandler* a_data, RE::FormType a_type)
	{
		for (const auto form : a_data->GetFormArray(a_type)) {
			if (!form || form->GetFormType() != a_type) {
				continue;
			}
			// Activators keep their model elsewhere than the two kinds of statics.
			const auto path = a_type == RE::FormType::Activator ? static_cast<RE::TESObjectACTI*>(form)->GetModel() :
			                                                      static_cast<RE::TESObjectSTAT*>(form)->GetModel();
			if (path && *path) {
				const auto model = Lower(path);
				if (std::ranges::any_of(settings.models, [&](const auto& a_part) { return model.contains(a_part); })) {
					emberBases.insert(form->GetFormID());
				}
			}
		}
	}

	// Plugin|FormID entries. Placed objects in open country are not loaded yet, so only the number is worked out here.
	void IndexForms(RE::TESDataHandler* a_data, const std::vector<std::string>& a_entries, std::unordered_set<RE::FormID>& a_forms)
	{
		for (const auto& entry : a_entries) {
			const auto bar = entry.find('|');
			const auto local = bar == std::string::npos ? 0 : static_cast<RE::FormID>(std::strtoul(entry.c_str() + bar + 1, nullptr, 16));
			if (const auto id = local ? a_data->LookupFormID(local, entry.substr(0, bar)) : 0) {
				a_forms.insert(id);
			} else {
				SKSE::log::warn("Not found: {}", entry);
			}
		}
	}

	void IndexEmbers()
	{
		const auto data = RE::TESDataHandler::GetSingleton();
		if (!data) {
			return;
		}
		IndexModels(data, RE::FormType::Static);
		IndexModels(data, RE::FormType::MovableStatic);
		IndexModels(data, RE::FormType::Activator);  // Put Out The Fires swaps the craters for these
		IndexForms(data, settings.sounds, fireSounds);
		IndexForms(data, settings.keepLit, keepLit);
		IndexForms(data, settings.smoke, smoke);
		SKSE::log::info("{} kinds of embers, {} fire sounds, {} kept lit, {} smokes", emberBases.size(), fireSounds.size(), keepLit.size(), smoke.size());
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_message)
	{
		switch (a_message->type) {
		case SKSE::MessagingInterface::kInputLoaded:
			if (settings.switchKey != 0) {
				static KeyHandler keys;
				RE::BSInputDeviceManager::GetSingleton()->AddEventSink(&keys);
			}
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			{
				IndexEmbers();
				Clone3D<RE::TESObjectSTAT>::Install(0);
				Clone3D<RE::BGSMovableStatic>::Install(2);  // its TESObjectSTAT part
				Clone3D<RE::TESObjectACTI>::Install(0);
				static CellHandler handler;
				RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESCellAttachDetachEvent>(&handler);
			}
			break;
		case SKSE::MessagingInterface::kSaveGame:
			{
				const std::scoped_lock guard{ lock };
				RestoreDisabled();  // in case an earlier save failed
				LiftDisabled();
			}
			break;
		case SKSE::MessagingInterface::kPreLoadGame:
			loadingSave = true;  // models made from here on are set right once the save's own state is known
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
			loadingSave = false;
			if (settings.log) {
				std::size_t off = 0;
				ForEachLoadedEmber([&](RE::TESObjectREFR* a_ref) { off += IsFireSound(a_ref) && a_ref->IsDisabled(); });
				SKSE::log::info("Sounds and thin smokes around the player that were off in this save: {}", off);
			}
			ForEachLoadedEmber(Refresh);
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SetUpLog();
	SKSE::Init(a_skse);
	LoadSettings();

	const auto serialization = SKSE::GetSerializationInterface();
	serialization->SetUniqueID(kPluginID);
	serialization->SetSaveCallback(OnSave);
	serialization->SetLoadCallback(OnLoad);
	serialization->SetRevertCallback(OnRevert);

	return SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
}
