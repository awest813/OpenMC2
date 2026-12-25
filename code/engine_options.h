#ifndef ENGINE_OPTIONS_H
#define ENGINE_OPTIONS_H

// The options this port adds (options.cfg), and their choices in the options screen. The screens of the game
// are part of its data and know nothing about these options, so their panel (engineoptionspanel.h) is laid out
// and drawn by the code. This part does not depend on the game and is unit tested.

#include<stddef.h>
#include<stdio.h>

namespace engine_options {

struct Choice
{
	long		value;
	const char*	text;
};

enum Id
{
	FULL_SCREEN = 0,
	UI_SCALE,
	PICTURE,
	VSYNC,
	FRAME_CAP,
	TIMESTEP,
	ANTI_ALIAS,
	MIPMAPS,
	ANISOTROPY,
	AUDIO_RATE,

	COUNT
};

struct Option
{
	const char*		label;
	const Choice*	choices;		// by value, one with a special meaning may follow at the end
	int				choiceCount;
	const char*		unit;			// for a value which is not one of the choices
	bool			needsRestart;
	bool			notInMission;	// changes the size the running mission was set up for
};

const int MAX_CHOICES = 10;

inline const Option& get( int id )
{
	static const Choice fullScreen[] = { { 0, "Window" }, { 1, "Full screen" } };
	static const Choice uiScale[] = { { 100, "100% (original)" }, { 125, "125%" }, { 150, "150%" }, { 200, "200%" },
									{ 250, "250%" }, { 300, "300%" }, { 0, "Automatic" } };
	static const Choice picture[] = { { 0, "Keep proportions" }, { 1, "Stretch to window" } };
	static const Choice vsync[] = { { -1, "Adaptive" }, { 0, "Off" }, { 1, "On" } };
	static const Choice frameCap[] = { { 0, "None" }, { 30, "30 fps" }, { 60, "60 fps" }, { 75, "75 fps" },
									{ 120, "120 fps" }, { 144, "144 fps" }, { 165, "165 fps" }, { 240, "240 fps" } };
	static const Choice timestep[] = { { 0, "Every frame (original)" }, { 30, "30 per second" }, { 60, "60 per second" } };
	static const Choice antiAlias[] = { { 0, "Off (original)" }, { 2, "2x" }, { 4, "4x" }, { 8, "8x" } };
	static const Choice mipmaps[] = { { 0, "Off" }, { 1, "As the original" }, { 2, "All textures" } };
	static const Choice anisotropy[] = { { 0, "Off" }, { 2, "2x" }, { 4, "4x" }, { 8, "8x" }, { 16, "16x" } };
	static const Choice audioRate[] = { { 22050, "22 kHz" }, { 44100, "44.1 kHz" }, { 48000, "48 kHz" } };

#define MC2_CHOICES( c ) c, (int)( sizeof( c ) / sizeof( c[0] ) )
	static const Option options[COUNT] =
	{
		{ "Display",				MC2_CHOICES( fullScreen ),	"",				false,	false },
		{ "Interface size",			MC2_CHOICES( uiScale ),		"%",			false,	true },
		{ "Picture",				MC2_CHOICES( picture ),		"",				false,	false },
		{ "Vertical sync",			MC2_CHOICES( vsync ),		"",				false,	false },
		{ "Frame rate limit",		MC2_CHOICES( frameCap ),	" fps",			false,	false },
		{ "Game updates",			MC2_CHOICES( timestep ),	" per second",	false,	false },
		{ "Anti-aliasing",			MC2_CHOICES( antiAlias ),	"x",			true,	false },
		{ "Mipmaps",				MC2_CHOICES( mipmaps ),		"",				true,	false },
		{ "Anisotropic filter",		MC2_CHOICES( anisotropy ),	"x",			false,	false },
		{ "Sound quality",			MC2_CHOICES( audioRate ),	" Hz",			true,	false },
	};
#undef MC2_CHOICES

	return options[id];
}

// The choice after (direction > 0) or before the value, starting over at the ends. options.cfg can hold a value
// which is not one of the choices, then it is the nearest one in that direction.
inline long step( int id, long value, int direction )
{
	const Option& option = get( id );
	const int count = option.choiceCount;

	for ( int i = 0; i < count; i++ )
	{
		if ( option.choices[i].value == value )
			return option.choices[( i + ( direction > 0 ? 1 : count - 1 ) ) % count].value;
	}

	int next = 0; // the first one above the value
	while ( next < count && option.choices[next].value < value )
		next++;
	if ( direction > 0 )
		return option.choices[next % count].value;
	return option.choices[( next + count - 1 ) % count].value;
}

inline void describe( int id, long value, char* buffer, size_t size )
{
	const Option& option = get( id );
	for ( int i = 0; i < option.choiceCount; i++ )
	{
		if ( option.choices[i].value == value )
		{
			snprintf( buffer, size, "%s", option.choices[i].text );
			return;
		}
	}

	snprintf( buffer, size, "%ld%s", value, option.unit );
}

struct Rect
{
	long left, top, right, bottom; // right and bottom are outside

	bool contains( long x, long y ) const { return x >= left && x < right && y >= top && y < bottom; }
	bool overlaps( const Rect& other ) const
	{
		return left < other.right && other.left < right && top < other.bottom && other.top < bottom;
	}
};

// Finds room for a box in the area, away from the things in use: as low as possible, then as far to the left as
// possible. The layout the box goes into comes from the game data, so it can't have a fixed place.
inline bool findFreeSpot( const Rect& area, const Rect* used, int usedCount, long width, long height, long margin, Rect* spot )
{
	const long STEP = 4;
	for ( long bottom = area.bottom - margin; bottom - height - margin >= area.top; bottom -= STEP )
	{
		for ( long left = area.left + margin; left + width + margin <= area.right; left += STEP )
		{
			const Rect wanted = { left - margin, bottom - height - margin, left + width + margin, bottom + margin };
			bool free = true;
			for ( int i = 0; i < usedCount && free; i++ )
				free = !wanted.overlaps( used[i] );
			if ( free )
			{
				const Rect found = { left, bottom - height, left + width, bottom };
				*spot = found;
				return true;
			}
		}
	}

	return false;
}

// Where everything in the panel is. One line for each option, then the note and the buttons
struct PanelLayout
{
	enum Button { BUTTON_DEFAULTS = 0, BUTTON_CANCEL, BUTTON_OK, BUTTON_COUNT };

	Rect	panel;
	Rect	title;
	Rect	rows[COUNT];
	Rect	previous[COUNT];
	Rect	values[COUNT];
	Rect	next[COUNT];
	Rect	note;
	Rect	buttons[BUTTON_COUNT];
};

// labelWidth, valueWidth: of the widest text, lineHeight: of the font
inline void layoutPanel( long screenWidth, long screenHeight, long labelWidth, long valueWidth, long noteWidth, long lineHeight,
						PanelLayout* layout )
{
	const long LINES = COUNT + 3;	// title, note, buttons
	const long PAD = 12;

	// closer together on a small screen
	long line = lineHeight + 8;
	if ( line * LINES + 2 * PAD > screenHeight )
		line = ( screenHeight - 2 * PAD ) / LINES;
	if ( line < 1 )
		line = 1;

	const long arrow = lineHeight + 4;
	long inner = labelWidth + 24 + arrow + valueWidth + 16 + arrow;
	if ( inner < noteWidth )
		inner = noteWidth;
	if ( inner > screenWidth - 2 * PAD )
		inner = screenWidth - 2 * PAD;

	Rect& panel = layout->panel;
	panel.left = ( screenWidth - inner ) / 2 - PAD;
	panel.right = panel.left + inner + 2 * PAD;
	panel.top = ( screenHeight - line * LINES ) / 2 - PAD;
	panel.bottom = panel.top + line * LINES + 2 * PAD;

	const long left = panel.left + PAD;
	const long right = panel.right - PAD;
	long y = panel.top + PAD;

	const Rect title = { left, y, right, y + line };
	layout->title = title;
	y += line;

	const long valueLeft = right - valueWidth - 16 - 2 * arrow;
	for ( int i = 0; i < COUNT; i++, y += line )
	{
		const Rect row = { left, y, right, y + line };
		const Rect previous = { valueLeft, y, valueLeft + arrow, y + line };
		const Rect next = { right - arrow, y, right, y + line };
		const Rect value = { previous.right, y, next.left, y + line };
		layout->rows[i] = row;
		layout->previous[i] = previous;
		layout->values[i] = value;
		layout->next[i] = next;
	}

	const Rect note = { left, y, right, y + line };
	layout->note = note;
	y += line;

	const long gap = 8;
	const long buttonWidth = ( inner - gap * ( PanelLayout::BUTTON_COUNT - 1 ) ) / PanelLayout::BUTTON_COUNT;
	for ( int i = 0; i < PanelLayout::BUTTON_COUNT; i++ )
	{
		const long x = left + i * ( buttonWidth + gap );
		const Rect button = { x, y + 2, x + buttonWidth, y + line };
		layout->buttons[i] = button;
	}
}

} // namespace engine_options

#endif // ENGINE_OPTIONS_H
