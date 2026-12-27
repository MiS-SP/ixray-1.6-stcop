#include "StdAfx.h"
#include "HudSound.h"

float HUD_SOUND_ITEM::g_fHudSndFrequency = 1.0f;
float HUD_SOUND_ITEM::g_fHudSndVolumeFactor = 1.0f;
float psHUDSoundVolume = 1.0f;
float psHUDStepSoundVolume = 1.0f;

void InitHudSoundSettings()
{
	psHUDSoundVolume = READ_IF_EXISTS(pSettings, r_float, "hud_sound", "hud_sound_vol_k", 1.0f);
	psHUDStepSoundVolume = READ_IF_EXISTS(pSettings, r_float, "hud_sound", "hud_step_sound_vol_k", 1.0f);
}

void HUD_SOUND_ITEM::LoadSound(const char* section, const char* line, HUD_SOUND_ITEM& hud_snd, int type, esound_type sound_type)
{
	string256 sound_line;

	string64 type_str;
	xr_sprintf(type_str, "%d|%u\n", type, (u32)sound_type);
	xr_string source_key = type_str;

	xr_strcpy(sound_line, line);
	for (int i = 0; pSettings->line_exist(section, sound_line);)
	{
		source_key += pSettings->r_string(section, sound_line);
		source_key += '\n';
		xr_sprintf(sound_line, "%s%d", line, ++i);
	}

	if (!hud_snd.sounds.empty() && hud_snd.m_source_key == source_key)
	{
		return;
	}

	hud_snd.m_source_key = source_key;
	hud_snd.m_activeSnd = nullptr;
	hud_snd.sounds.clear();

	xr_strcpy(sound_line, line);
	int k = 0;

	while (pSettings->line_exist(section, sound_line))
	{
		hud_snd.sounds.push_back(SSnd());
		SSnd& s = hud_snd.sounds.back();

		LoadSound(section, sound_line, s.snd, type, &s.volume, &s.delay, sound_type);
		xr_sprintf(sound_line, "%s%d", line, ++k);
	}//while
}

void HUD_SOUND_ITEM::LoadSound(const char* section, const char* line, ref_sound& snd, int type, float* volume, float* delay, esound_type sound_type)
{
	const char* str = pSettings->r_string(section, line);
	string256 buf_str;

	int	count = _GetItemCount(str);
	R_ASSERT2(count, make_string<const char*>(
		"In section [%s], line [%s] does not contain sound", section, line));

	_GetItem(str, 0, buf_str);
	snd.create(buf_str, sound_type, type);

	if (volume != nullptr)
	{
		*volume = 1.f;
		if (count > 1)
		{
			_GetItem(str, 1, buf_str);
			if (xr_strlen(buf_str) > 0)
			{
				*volume = (float)atof(buf_str);
			}
		}
	}

	if (delay != nullptr)
	{
		*delay = 0;
		if (count > 2)
		{
			_GetItem(str, 2, buf_str);
			if (xr_strlen(buf_str) > 0)
			{
				*delay = (float)atof(buf_str);
			}
		}
	}
}

void HUD_SOUND_ITEM::DestroySound(HUD_SOUND_ITEM& hud_snd)
{
	for (SSnd& it : hud_snd.sounds)
	{
		it.snd.destroy();
	}

	hud_snd.sounds.clear();
	hud_snd.m_activeSnd = nullptr;
}

namespace
{
	HUD_SOUND_ITEM::SSnd* SelectHudSound(HUD_SOUND_ITEM& Item, u8 Index)
	{
		if (Item.sounds.empty())
		{
			Item.m_activeSnd = nullptr;
			return nullptr;
		}

		if (Item.m_b_exclusive)
		{
			HUD_SOUND_ITEM::StopSound(Item);
		}

		const u32 Count = static_cast<u32>(Item.sounds.size());
		const u32 Selected = Index != u8(-1) && Index < Count ? Index : Random.randI(Count);
		Item.m_activeSnd = &Item.sounds[Selected];
		return Item.m_activeSnd;
	}

	float HudSoundVolume(const HUD_SOUND_ITEM::SSnd& Layer)
	{
		// The HUD playback scale does not affect AI hearing.
		const float Volume = Layer.volume * HUD_SOUND_ITEM::g_fHudSndVolumeFactor;
		return _valid(Volume) ? Volume : 0.f;
	}

	void PlayHudSoundLayer(HUD_SOUND_ITEM::SSnd& Layer, const Fvector& Position, const CObject* Parent, bool HudMode, bool AllowOverlap, u32 Flags)
	{
		if (HudMode)
		{
			Flags |= sm_2D;
		}

		float Volume = HudSoundVolume(Layer);
		float PlaybackScale = HudMode ? psHUDSoundVolume : 1.0f;
		Fvector SoundPosition = HudMode ? zero_vel : Position;
		auto* Owner = const_cast<CObject*>(Parent);
		if (AllowOverlap)
		{
			Layer.snd.play_no_feedback(Owner, Flags, Layer.delay, &SoundPosition, &Volume,
				&HUD_SOUND_ITEM::g_fHudSndFrequency, nullptr, &PlaybackScale);
		}
		else
		{
			Layer.snd.play_at_pos(Owner, SoundPosition, Flags, Layer.delay);
			Layer.snd.set_volume(Volume);
			Layer.snd.set_frequency(HUD_SOUND_ITEM::g_fHudSndFrequency);
			Layer.snd.SetBaseVolumeScale(PlaybackScale);
		}
	}
}

void HUD_SOUND_ITEM::PlaySound(HUD_SOUND_ITEM& hud_snd, const Fvector& position, const CObject* parent, bool b_hud_mode, bool looped, bool allowOverlap, u8 index)
{
	if (SSnd* Layer = SelectHudSound(hud_snd, index))
	{
		PlayHudSoundLayer(*Layer, position, parent, b_hud_mode, allowOverlap, looped ? sm_Looped : 0);
	}
}

void HUD_SOUND_ITEM::StopSound(HUD_SOUND_ITEM& hud_snd)
{
	for (SSnd& it : hud_snd.sounds)
	{
		it.snd.stop();
	}

	hud_snd.m_activeSnd = nullptr;
}

HUD_SOUND_COLLECTION::HUD_SOUND_COLLECTION() : m_alias("")
{
	m_sound_items.clear();

	m_sound_items.resize(m_sound_items.size() + 1);
	HUD_SOUND_ITEM& snd_item = m_sound_items.back();
	snd_item.m_alias = "sndByMotion";
	snd_item.m_b_exclusive = false;
}

//----------------------------------------------------------
HUD_SOUND_COLLECTION::~HUD_SOUND_COLLECTION()
{
	Clear();
}

void HUD_SOUND_COLLECTION::Clear()
{

	for (HUD_SOUND_ITEM& it : m_sound_items)
	{
		HUD_SOUND_ITEM::StopSound(it);
		HUD_SOUND_ITEM::DestroySound(it);
	}

	m_sound_items.clear();
}

HUD_SOUND_ITEM* HUD_SOUND_COLLECTION::FindSoundItem(const char* alias, bool b_assert)
{
	xr_vector<HUD_SOUND_ITEM>::iterator it = std::find(m_sound_items.begin(),m_sound_items.end(),alias);
	
	if (it != m_sound_items.end())
	{
		return &*it;
	}
    else
    {
		R_ASSERT3(!b_assert,"sound item not found in collection", alias);
        return nullptr;
	}
}

void HUD_SOUND_COLLECTION::PlaySound(HUD_SOUND_ITEM* snd_item, const Fvector& position, const CObject* parent, bool hud_mode, bool looped, bool allowOverlap, u8 index)
{
	for (HUD_SOUND_ITEM& Item : m_sound_items)
	{
		if (Item.m_b_exclusive)
		{
			HUD_SOUND_ITEM::StopSound(Item);
		}
	}

	HUD_SOUND_ITEM::PlaySound(*snd_item, position, parent, hud_mode, looped, allowOverlap, index);
}

void HUD_SOUND_COLLECTION::PlaySound(const char* alias, const Fvector& position, const CObject* parent, bool hud_mode, bool looped, bool allowOverlap, u8 index)
{
	HUD_SOUND_ITEM* snd_item = FindSoundItem(alias, false);
	if (snd_item != nullptr)
	{
		HUD_SOUND_ITEM::PlaySound(*snd_item, position, parent, hud_mode, looped, allowOverlap, index);
	}
}

void HUD_SOUND_COLLECTION::StopSound(const char* alias)
{
	HUD_SOUND_ITEM* snd_item = FindSoundItem(alias, true);
	HUD_SOUND_ITEM::StopSound(*snd_item);
}

void HUD_SOUND_COLLECTION::SetPosition(const char* alias, const Fvector& pos)
{
    HUD_SOUND_ITEM* snd_item = FindSoundItem(alias, false);
    if (snd_item != nullptr && snd_item->playing())
	{
		snd_item->set_position(pos);
	}
}

void HUD_SOUND_COLLECTION::StopAllSounds()
{
	for (HUD_SOUND_ITEM& it : m_sound_items)
	{
		HUD_SOUND_ITEM::StopSound(it);
	}
}

void HUD_SOUND_COLLECTION::LoadSound(const char* section, const char* line, const char* alias, bool exclusive, int type, esound_type sound_type)
{
	HUD_SOUND_ITEM* snd_item = FindSoundItem(alias, false);
	if (snd_item)
	{
		HUD_SOUND_ITEM::LoadSound(section, line, *snd_item, type, sound_type);
		snd_item->m_alias = alias;
		snd_item->m_b_exclusive = exclusive;
	}
	else
	{
		m_sound_items.resize(m_sound_items.size() + 1);
		HUD_SOUND_ITEM& snd_item_new = m_sound_items.back();
		HUD_SOUND_ITEM::LoadSound(section, line, snd_item_new, type, sound_type);
		snd_item_new.m_alias = alias;
		snd_item_new.m_b_exclusive = exclusive;
	}
}

//Alundaio:
/*
It's usage is to play a group of sounds HUD_SOUND_ITEMs as if they were a single layered entity. This is a achieved by
wrapping the class around HUD_SOUND_COLLECTION and tagging them with the same alias. This way, when one for example
sndShot is played, it will play all the sound items with the same alias.
*/
//----------------------------------------------------------
HUD_SOUND_COLLECTION_LAYERED::~HUD_SOUND_COLLECTION_LAYERED()
{
	m_sound_items.clear();
}

void HUD_SOUND_COLLECTION_LAYERED::StopAllSounds()
{
	for (HUD_SOUND_COLLECTION& it : m_sound_items)
	{
		it.StopAllSounds();
	}
}

void HUD_SOUND_COLLECTION_LAYERED::StopSound(const char* alias)
{
	for (HUD_SOUND_COLLECTION& it : m_sound_items)
	{
		if (it.m_alias == alias)
		{
			it.StopSound(alias);
		}
	}
}

void HUD_SOUND_COLLECTION_LAYERED::SetPosition(const char* alias, const Fvector& pos)
{
	for (HUD_SOUND_COLLECTION& it : m_sound_items)
	{
		if (it.m_alias == alias)
		{
			it.SetPosition(alias, pos);
		}
	}
}

void HUD_SOUND_COLLECTION_LAYERED::PlaySound(const char* alias, const Fvector& position, const CObject* parent, bool hud_mode, bool looped, bool allowOverlap, u8 index)
{
	// LoadSound replaces the whole alias and appends its layers together.
	const auto Matches = [alias](const HUD_SOUND_COLLECTION& Collection) { return Collection.m_alias == alias; };
	const auto First = std::find_if(m_sound_items.begin(), m_sound_items.end(), Matches);
	auto Last = First;
	HUD_SOUND_ITEM::SSnd* ShotLayer = nullptr;
	float BestRange = 0.f;
	for (; Last != m_sound_items.end() && Matches(*Last); ++Last)
	{
		// Pick each variation once. Keep distance and volume from the same layer.
		HUD_SOUND_ITEM* Item = Last->FindSoundItem(alias, false);
		auto* Layer = Item ? SelectHudSound(*Item, index) : nullptr;
		if (!Layer || looped || !Layer->snd.handle() || Layer->snd._sound_type() != st_Shooting || !Layer->snd._g_type())
		{
			continue;
		}

		const float Volume = HudSoundVolume(*Layer);
		const float Range = CSound_params::AIEventRange(Layer->snd.handle()->MaxAIDistance(), Volume);
		if (Range > BestRange || (Range == BestRange && ShotLayer && Volume > HudSoundVolume(*ShotLayer)))
		{
			ShotLayer = Layer;
			BestRange = Range;
		}
	}

	for (auto It = First; It != Last; ++It)
	{
		HUD_SOUND_ITEM* Item = It->FindSoundItem(alias, false);
		if (!Item || !Item->m_activeSnd)
		{
			continue;
		}

		auto& Layer = *Item->m_activeSnd;
		u32 Flags = looped ? sm_Looped : 0;
		if (!looped && Layer.snd.handle() && Layer.snd._sound_type() == st_Shooting)
		{
			Flags = (&Layer == ShotLayer) ? sm_OneAIEvent : sm_NoAIEvents;
		}
		PlayHudSoundLayer(Layer, position, parent, hud_mode, allowOverlap, Flags);
	}
}

HUD_SOUND_ITEM* HUD_SOUND_COLLECTION_LAYERED::FindSoundItem(const char* alias, bool b_assert)
{
	for (HUD_SOUND_COLLECTION& it : m_sound_items)
	{
		if (it.m_alias == alias)
		{
			return it.FindSoundItem(alias, b_assert);
		}
	}

    return nullptr;
}

void HUD_SOUND_COLLECTION_LAYERED::LoadSound(const char* section, const char* line, const char* alias, bool exclusive, int type, esound_type sound_type)
{
	if (!pSettings->line_exist(section, line))
	{
		return;
	}

	const char* str = pSettings->r_string(section, line);
	string256 buf_str;

	int	count = _GetItemCount(str);
	R_ASSERT2(count, make_string<const char*>(
		"In section [%s], line [%s] does not contain sound", section, line));

	_GetItem(str, 0, buf_str);
	std::erase_if(m_sound_items, [alias](const HUD_SOUND_COLLECTION& Item) { return Item.m_alias == alias; });
	
	if (pSettings->section_exist(buf_str))
	{
		string256 sound_line;
		xr_strcpy(sound_line, "snd_1_layer");
		int k = 1;

		while (pSettings->line_exist(buf_str, sound_line))
		{
			m_sound_items.resize(m_sound_items.size() + 1);
			HUD_SOUND_COLLECTION& snd_item = m_sound_items.back();
			snd_item.LoadSound(buf_str, sound_line, alias, exclusive, type, sound_type);
			snd_item.m_alias = alias;
			xr_sprintf(sound_line, "snd_%d_layer", ++k);
		}
	}
	else //For compatibility with normal HUD_SOUND_COLLECTION sounds
	{
		m_sound_items.resize(m_sound_items.size() + 1);
		HUD_SOUND_COLLECTION& snd_item = m_sound_items.back();
		snd_item.LoadSound(section, line, alias, exclusive, type, sound_type);
		snd_item.m_alias = alias;
	}
}

void HUD_SOUND_COLLECTION_LAYERED::LoadSound(CInifile const* ini, const char* section, const char* line, const char* alias, bool exclusive, int type, esound_type sound_type)
{
	const char* str = ini->r_string(section, line);
	string256 buf_str;

	int	count = _GetItemCount(str);
	R_ASSERT2(count, make_string<const char*>(
		"In section [%s], line [%s] does not contain sound", section, line));

	_GetItem(str, 0, buf_str);
	std::erase_if(m_sound_items, [alias](const HUD_SOUND_COLLECTION& Item) { return Item.m_alias == alias; });

	if (ini->section_exist(buf_str))
	{
		string256 sound_line;
		xr_strcpy(sound_line, "snd_1_layer");
		int k = 1;
		while (ini->line_exist(buf_str, sound_line))
		{
			m_sound_items.resize(m_sound_items.size() + 1);
			HUD_SOUND_COLLECTION& snd_item = m_sound_items.back();
			snd_item.LoadSound(buf_str, sound_line, alias, exclusive, type, sound_type);
			snd_item.m_alias = alias;
			xr_sprintf(sound_line, "snd_%d_layer", ++k);
		}
	}
	else //For compatibility with normal HUD_SOUND_COLLECTION sounds
	{
		m_sound_items.resize(m_sound_items.size() + 1);
		HUD_SOUND_COLLECTION& snd_item = m_sound_items.back();
		snd_item.LoadSound(section, line, alias, exclusive, type, sound_type);
		snd_item.m_alias = alias;
	}
}
//-Alundaio