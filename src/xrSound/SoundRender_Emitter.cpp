#include "stdafx.h"


#include "SoundRender_Emitter.h"
#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "SoundRender_TargetA.h"

extern	u32				psSoundModel;
extern	float			psSoundVEffects;

void CSoundRender_Emitter::set_position(const Fvector& pos)
{
	if (_valid(pos))
	{
		p_source.position = pos;
	}

	bMoved = true;
}

void CSoundRender_Emitter::SetBaseVolumeScale(float Scale)
{
	set_base_volume(source()->m_fBaseVolume * Scale);
}

CSoundRender_Emitter::CSoundRender_Emitter(void)
{

#ifdef DEBUG
	static	u32			incrementalID = 0;
	dbg_ID				= ++incrementalID;
#endif
	target						= nullptr;
//.	source						= nullptr;
	owner_data					= nullptr;
	smooth_volume				= 1.f;
	occluder_volume				= 1.f;
	fade_volume					= 1.f;
	occluder[0].set				(0,0,0);
	occluder[1].set				(0,0,0);
	occluder[2].set				(0,0,0);
	m_current_state				= stStopped;
	set_cursor					(0);
	bMoved						= true;
	b2D							= false;
	bIntro						= false;
	bStopping					= false;
	bRewind						= false;
	iPaused						= 0;
	fTimeStarted				= 0.0f;
	fTimeToStop				= 0.0f;
	fTimeToPropagade			= 0.0f;
	marker						= 0xabababab;
	starting_delay				= 0.f;
	priority_scale				= 1.f;
	m_cur_handle_cursor			= 0;
}

CSoundRender_Emitter::~CSoundRender_Emitter(void)
{
	// try to release dependencies, events, for example
	Event_ReleaseOwner	();
}

//////////////////////////////////////////////////////////////////////
void CSoundRender_Emitter::Event_ReleaseOwner()
{
	if	(!(owner_data))			return;

	for (u32 it=0; it<SoundRender->s_events.size(); it++){
		if (owner_data == SoundRender->s_events[it].first){
			SoundRender->s_events.erase(SoundRender->s_events.begin()+it);
			it	--;
		}
	}
}

void CSoundRender_Emitter::Event_Propagade	()
{
	if (Propagation == AIPropagation::Once)
	{
		// A delayed layer can enter stStarting later and reset its pulse timer.
		Propagation = AIPropagation::Disabled;
	}
	else
	{
		fTimeToPropagade += ::Random.randF(s_f_def_event_pulse - 0.030f, s_f_def_event_pulse + 0.030f);
	}
	if (!(owner_data))			return;
	if (0==owner_data->g_type)	return;
	if (0==owner_data->g_object)return;
	if (0==SoundRender->Handler)return;

	VERIFY						(_valid(p_source.volume));
	// Calculate range
	const float range = CSound_params::AIEventRange(p_source.max_ai_distance, p_source.volume);
	if (range<0.1f)				return;

	// Inform objects
	SoundRender->s_events.push_back	(std::make_pair(owner_data,range));
}

void CSoundRender_Emitter::switch_to_2D()
{
 	b2D 						= true;	
	set_priority				(100.f);
}

void CSoundRender_Emitter::switch_to_Intro()
{
	bIntro = true;
	b2D = true;
	set_priority(100.f);
}

void CSoundRender_Emitter::switch_to_3D()						
{ 	
	b2D 						= false;											
}

u32	CSoundRender_Emitter::play_time	( )
{ 
	if(m_current_state==stPlaying				|| 
			m_current_state==stPlayingLooped	|| 
			m_current_state==stSimulating		|| 
			m_current_state==stSimulatingLooped		
	)
		return iFloor((SoundRender->fTimer_Value-fTimeStarted)*1000.0f);
	else
		return 0; 
}

u32 CSoundRender_Emitter::Sequence::SourceId(u32 Part) const
{
	// The common case is one uninterrupted playlist, including repeated combat themes.
	if (Changes.empty())
	{
		return Sources[Part < Sources.size() ? Part : Part % Sources.size()];
	}
	const auto Next = std::upper_bound(Changes.begin(), Changes.end(), Part,
		[](u32 Value, const Span& Entry) { return Value < Entry.First; });
	const Span Range = Next == Changes.begin() ? Span{0, 0} : *std::prev(Next);
	const u32 End = Next == Changes.end() ? static_cast<u32>(Sources.size()) : Next->Offset;
	return Sources[Range.Offset + (Part - Range.First) % (End - Range.Offset)];
}

CSoundRender_Source* CSoundRender_Emitter::Sequence::At(u32 Part) const
{
	return SoundRender->SourceAt(SourceId(Part));
}

void CSoundRender_Emitter::Sequence::Append(u32 SourceIndex)
{
	if (!Count || SourceId(Count) != SourceIndex)
	{
		const Span Last = Changes.empty() ? Span{0, 0} : Changes.back();
		if (Count - Last.First > Sources.size() - Last.Offset)
		{
			// Preserve an earlier repetition without expanding it when the next track changes.
			Changes.push_back({Count, static_cast<u32>(Sources.size())});
		}
		Sources.push_back(SourceIndex);
	}
	++Count;
}

void CSoundRender_Emitter::BeginSequence()
{
	Parts = xr_make_unique<Sequence>();
	Parts->Sources.reserve(3);
	Parts->Append(source()->SourceIndex);
	Filtered = false;
}

void CSoundRender_Emitter::TailAttached(u32 PreviousLength, u32 SourceIndex)
{
	if (!Parts)
	{
		BeginSequence();
	}

	Parts->Append(SourceIndex);
	if (!target || !target->get_Rendering())
	{
		return;
	}

	// With looping enabled the decoder can already be at the beginning of the old cycle.
	const bool Wrapped = m_current_state == stPlayingLooped &&
		m_stream_cursor < sdef_target_count * static_cast<CSoundRender_TargetA*>(target)->buf_block;
	if (Wrapped || m_stream_cursor > PreviousLength)
	{
		Parts->LateTail = std::min(Parts->LateTail, PreviousLength);
		SoundRender->TailQueuePending = true;
	}
}

void CSoundRender_Emitter::SyncFilter(bool ModeChanged)
{
	if (!Parts)
	{
		if (ModeChanged && owner_data)
		{
			Filtered = SoundRender->StreamerModeActive && source()->IsStreamerMuted();
		}
		return;
	}

	if ((ModeChanged || Parts->LateTail != u32(-1)) && target && target->get_Rendering() && !bRewind && !iPaused)
	{
		const u32 PreviousLoopLength = m_current_state == stPlayingLooped && Parts->LateTail != u32(-1) ? Parts->LateTail : 0;
		static_cast<CSoundRender_TargetA*>(target)->RefreshQueue(ModeChanged, PreviousLoopLength);
	}
	if (!SoundRender->StreamerModeActive)
	{
		Parts->MutedBlocks = 0;
	}
	Parts->LateTail = u32(-1);
}

void CSoundRender_Emitter::set_cursor(u32 Position)
{
	m_stream_cursor = Position;
	if (!Parts || (Position >= m_cur_handle_cursor && Position - m_cur_handle_cursor < source()->dwBytesTotal))
	{
		return;
	}

	// Offsets are derived from the source cache only when the cursor crosses a boundary.
	auto& Index = Parts->Index;
	if (!Position)
	{
		Index = 0;
		m_cur_handle_cursor = 0;
	}
	while (Index && Position < m_cur_handle_cursor)
	{
		m_cur_handle_cursor -= Parts->At(--Index)->dwBytesTotal;
	}

	auto* Next = Parts->At(Index);
	while (Position - m_cur_handle_cursor >= Next->dwBytesTotal)
	{
		if (Index + 1 >= Parts->Count)
		{
			break;
		}
		if (Index == Parts->Visited)
		{
			++Parts->Visited;
			owner_data->fn_attached[0] = owner_data->fn_attached[1];
			owner_data->fn_attached[1] = "";
		}
		m_cur_handle_cursor += Next->dwBytesTotal;
		Next = Parts->At(++Index);
	}

	if (source() != Next)
	{
		owner_data->handle = Next;
		if (target)
		{
			static_cast<CSoundRender_TargetA*>(target)->source_changed();
		}
	}
}

u32 CSoundRender_Emitter::get_cursor(bool b_absolute) const
{
	if(b_absolute)
		return 	m_stream_cursor;
	else
	{
		VERIFY(m_stream_cursor >= m_cur_handle_cursor);
		return m_stream_cursor - m_cur_handle_cursor;
	}
}

u32 CSoundRender_Emitter::QueuePosition(u32 End, u32 BytesBehind) const
{
	const u32 Total = get_bytes_total();
	if (m_current_state == stPlayingLooped && Total)
	{
		return u32((u64(End) + Total - BytesBehind % Total) % Total);
	}
	return End >= BytesBehind ? End - BytesBehind : 0;
}

// Distances are measured backwards from the decoder cursor. Bit zero is the oldest buffer.
static u32 OverlappingBlocks(u32 Near, u32 Far, u32 BlockSize)
{
	static_assert(sdef_target_count > 0 && sdef_target_count < 32);
	u32 Mask = 0;
	for (u32 Index = 0; Index < sdef_target_count; ++Index)
	{
		if (Near < (Index + 1) * BlockSize && Far > Index * BlockSize)
		{
			Mask |= 1u << (sdef_target_count - 1 - Index);
		}
	}
	return Mask;
}

u32 CSoundRender_Emitter::FilteredBlocks(u32 BlockSize) const
{
	// Inspect only parts still covered by read-ahead, without touching the decoder.
	u32 Index = Parts->Index;
	u32 Start = m_cur_handle_cursor;
	u32 Position = m_stream_cursor;
	u32 Behind = 0;
	u32 Mask = 0;
	const u32 QueueSize = BlockSize * sdef_target_count;
	while (Behind < QueueSize)
	{
		auto* Part = Parts->At(Index);
		const u32 Length = Position - Start;
		const u32 Padding = Length > Part->dwBytesTotal ? Length - Part->dwBytesTotal : 0;
		if (Length > Padding && Part->IsStreamerMuted())
		{
			Mask |= OverlappingBlocks(Behind + Padding, Behind + Length, BlockSize);
		}
		Behind += Length;
		if (Behind >= QueueSize || Mask == (1u << sdef_target_count) - 1)
		{
			break;
		}
		if (!Index)
		{
			if (m_current_state != stPlayingLooped || !get_bytes_total())
			{
				break;
			}
			Index = Parts->Count;
			Start = get_bytes_total();
		}
		Position = Start;
		Start -= Parts->At(--Index)->dwBytesTotal;
	}
	return Mask;
}

u32 CSoundRender_Emitter::QueueChanges(u32 BlockSize, bool ModeChanged)
{
	u32 Mask = 0;
	if (ModeChanged)
	{
		// On a rule reload both old and new matches matter, even within the same block.
		Mask = Parts->MutedBlocks;
		if (SoundRender->StreamerModeActive)
		{
			Mask |= FilteredBlocks(BlockSize);
		}
	}
	if (m_stream_cursor > Parts->LateTail)
	{
		Mask |= OverlappingBlocks(0, m_stream_cursor - Parts->LateTail, BlockSize);
	}
	return Mask;
}
