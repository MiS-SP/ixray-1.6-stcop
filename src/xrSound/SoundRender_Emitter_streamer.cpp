#include "stdafx.h"


#include "SoundRender_Core.h"
#include "SoundRender_Source.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Target.h"

void	CSoundRender_Emitter::fill_data(u8* _dest, u32 offset, u32 size)
{
/*
	Msg				("stream: %10s - %d",*source->fname,size);
	CopyMemory	(_dest,&source->m_buffer.front()+offset,size);
	return;
//*/
/*
	Memory.mem_fill	(_dest,0,size);	// debug only
	//	Msg			("stream: %10s - %d",*source->fname,size);
	int				dummy;
	ov_pcm_seek		(source->ovf,(psSoundFreq==sf_22K)?offset:offset/2);
//	ov_pcm_seek		(source->ovf,0);
	char* dest		= (char*)_dest;
	u32	left		= size;
	while (left)
	{                     
		int ret		= ov_read(source->ovf,dest,left,0,2,1,&dummy);
//		Msg			("Part: %d - %d",left,ret);
		if (ret==0){	
        	ret=0;
        	break;
        }if (ret>0){
			left		-= ret;
			dest		+= ret;
		}else{
			switch (ret){
			case OV_HOLE:		Msg("OV_HOLE");		continue; break;
			case OV_EBADLINK:	Msg("OV_EBADLINK"); continue; break;
			}
			break;
		}
	}
//	Msg			("Final: %d - %d",size,size-left);
/*/
//*
	u32		line_size						= SoundRender->cache.get_linesize();
	u32		line							= offset / line_size;

	// prepare for first line (it can be unaligned)
	u32		line_offs						= offset - line*line_size;
	u32		line_amount						= line_size - line_offs;
	
	while	(size)
	{
		// cache access
		if (SoundRender->cache.request(source()->CAT,line))		
		{
			source()->decompress	(line,target->get_data());
		}
                                                
		// fill block
		u32		blk_size	= std::min(size,line_amount);
		u8*		ptr			= (u8*)SoundRender->cache.get_dataptr(source()->CAT,line);
		CopyMemory			(_dest,ptr+line_offs,blk_size);
		
		// advance
		line		++	;
		size		-=	blk_size;
		_dest		+=	blk_size;
		offset		+=	blk_size;
		line_offs	=	0;
		line_amount	=	line_size;
	}
}

void CSoundRender_Emitter::fill_block(u8* Destination, u32 Size, u32 ReplacedBlock)
{
	// Single sounds are culled by the FSM. They never need per-block filter bookkeeping.
	if (!Parts)
	{
		const u32 Total = source()->dwBytesTotal;
		while (Size)
		{
			if (m_stream_cursor >= Total)
			{
				if (m_current_state != stPlayingLooped || !Total)
				{
					Memory.mem_fill(Destination, 0, Size);
					m_stream_cursor += Size;
					return;
				}
				m_stream_cursor %= Total;
			}

			const u32 Count = std::min(Size, Total - m_stream_cursor);
			fill_data(Destination, m_stream_cursor, Count);
			m_stream_cursor += Count;
			Size -= Count;
			Destination += Count;
		}
		return;
	}

	const u32 Total = get_bytes_total();
	const bool Filtering = SoundRender->StreamerModeActive;
	bool Muted = false;
	while (Size)
	{
		if (m_stream_cursor >= Total)
		{
			if (m_current_state != stPlayingLooped || !Total)
			{
				// Count padding so an attachment or toggle can reconstruct the queue head.
				Memory.mem_fill(Destination, 0, Size);
				m_stream_cursor += Size;
				break;
			}
			set_cursor(m_stream_cursor % Total);
		}

		if (m_stream_cursor - m_cur_handle_cursor >= source()->dwBytesTotal)
		{
			set_cursor(m_stream_cursor);
		}
		const u32 Offset = m_stream_cursor - m_cur_handle_cursor;
		if (Offset >= source()->dwBytesTotal)
		{
			Memory.mem_fill(Destination, 0, Size);
			m_stream_cursor += Size;
			break;
		}

		const u32 Count = std::min({Size, Total - m_stream_cursor, source()->dwBytesTotal - Offset});
		if (Filtering && source()->IsStreamerMuted())
		{
			Memory.mem_fill(Destination, 0, Count);
			Muted = true;
		}
		else
		{
			fill_data(Destination, Offset, Count);
		}
		Destination += Count;
		Size -= Count;
		m_stream_cursor += Count;
	}

	if (Filtering)
	{
		if (!ReplacedBlock)
		{
			Parts->MutedBlocks >>= 1;
			ReplacedBlock = 1u << (sdef_target_count - 1);
		}
		if (Muted)
		{
			Parts->MutedBlocks |= ReplacedBlock;
		}
		else
		{
			Parts->MutedBlocks &= ~ReplacedBlock;
		}
	}
}

u32	CSoundRender_Emitter::get_bytes_total()	const	
{
	u32 res = owner_data->dwBytesTotal;
	return res;
}

float CSoundRender_Emitter::get_length_sec() const
{
	float res = owner_data->get_length_sec();
	return res;
}
