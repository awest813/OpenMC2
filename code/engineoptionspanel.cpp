#include"engineoptionspanel.h"
#include"prefs.h"
#include"userinput.h"
#include"gamesound.h"
#include"utilities.h"

using namespace engine_options;

static const char OPEN_TEXT[] = "More options (F2)";
static const char TITLE_TEXT[] = "More options";
static const char NOTE_TEXT[] = "* after a restart of the game";
static const char* const BUTTON_TEXTS[PanelLayout::BUTTON_COUNT] = { "Defaults", "Cancel", "OK" };

static const long BACK_COLOR = 0xff000000;
static const long HIGHLIGHT_COLOR = 0xffffffff;

static long dimmed( long color )
{
	return 0xff000000 | ( ( color >> 1 ) & 0x007f7f7f );
}

static GUI_RECT guiRect( const Rect& rect )
{
	GUI_RECT result = { rect.left, rect.top, rect.right, rect.bottom };
	return result;
}

static bool keyPressed( gosEnum_KeyIndex key )
{
	return gos_GetKeyStatus( key ) == KEY_PRESSED;
}

EngineOptionsPanel::EngineOptionsPanel()
{
	color = HIGHLIGHT_COLOR;
	bOpen = false;
	bClosing = false;
	bInMission = false;
	selected = 0;
	memset( values, 0, sizeof( values ) );
	memset( &openButton, 0, sizeof( openButton ) );
	memset( &layout, 0, sizeof( layout ) );
}

void EngineOptionsPanel::init( const aFont& newFont, long newColor, const Rect& area, const std::vector<Rect>& used )
{
	font = newFont;
	color = 0xff000000 | newColor;

	const long width = (long)font.width( OPEN_TEXT ) + 12;
	const long height = (long)font.height() + 6;
	if ( !findFreeSpot( area, used.data(), (int)used.size(), width, height, 4, &openButton ) )
	{
		// no room on the page: the corner of the screen
		const long bottom = Environment.screenHeight;
		const Rect corner = { 0, bottom - height, width, bottom };
		openButton = corner;
	}
}

void EngineOptionsPanel::begin( const CPrefs& prefs, bool inMission )
{
	bOpen = true;
	bClosing = false;
	bInMission = inMission;
	selected = 0;
	read( prefs );

	long labelWidth = 0;
	long valueWidth = 0;
	for ( int i = 0; i < COUNT; i++ )
	{
		const Option& option = get( i );
		char text[128];
		snprintf( text, sizeof( text ), "%s *", option.label );
		labelWidth = max( labelWidth, (long)font.width( text ) );
		describe( i, values[i], text, sizeof( text ) );
		valueWidth = max( valueWidth, (long)font.width( text ) );
		for ( int j = 0; j < option.choiceCount; j++ )
			valueWidth = max( valueWidth, (long)font.width( option.choices[j].text ) );
	}

	layoutPanel( Environment.screenWidth, Environment.screenHeight, labelWidth, valueWidth, (long)font.width( NOTE_TEXT ),
				(long)font.height(), &layout );
}

void EngineOptionsPanel::read( const CPrefs& prefs )
{
	values[FULL_SCREEN] = prefs.fullScreen;
	values[UI_SCALE] = prefs.uiScale;
	values[PICTURE] = prefs.stretchToFit;
	values[VSYNC] = prefs.vsync;
	values[FRAME_CAP] = prefs.maxFrameRate;
	values[TIMESTEP] = prefs.fixedTimestep;
	values[ANTI_ALIAS] = prefs.antiAlias;
	values[MIPMAPS] = prefs.mipmaps;
	values[ANISOTROPY] = prefs.anisotropy;
	values[AUDIO_RATE] = prefs.audioRate;
}

void EngineOptionsPanel::write( CPrefs& prefs ) const
{
	prefs.fullScreen = values[FULL_SCREEN] != 0;
	prefs.uiScale = values[UI_SCALE];
	prefs.stretchToFit = values[PICTURE] != 0;
	prefs.vsync = values[VSYNC];
	prefs.maxFrameRate = values[FRAME_CAP];
	prefs.fixedTimestep = values[TIMESTEP];
	prefs.antiAlias = values[ANTI_ALIAS];
	prefs.mipmaps = values[MIPMAPS];
	prefs.anisotropy = values[ANISOTROPY];
	prefs.audioRate = values[AUDIO_RATE];
}

bool EngineOptionsPanel::isLocked( int id ) const
{
	return bInMission && get( id ).notInMission;
}

void EngineOptionsPanel::change( int id, int direction )
{
	if ( isLocked( id ) )
	{
		soundSystem->playDigitalSample( LOG_WRONGBUTTON );
		return;
	}

	values[id] = step( id, values[id], direction );
	soundSystem->playDigitalSample( LOG_VIDEOBUTTONS );
}

bool EngineOptionsPanel::updateButton()
{
	if ( keyPressed( KEY_F2 )
		|| ( userInput->isLeftClick() && openButton.contains( userInput->getMouseX(), userInput->getMouseY() ) ) )
	{
		soundSystem->playDigitalSample( LOG_VIDEOBUTTONS );
		return true;
	}

	return false;
}

void EngineOptionsPanel::update( CPrefs& prefs, const CPrefs& defaults )
{
	if ( bClosing )
	{
		// buttons of the page act on the release, this one was not meant for what is behind the panel
		if ( gos_GetKeyStatus( KEY_LMOUSE ) == KEY_FREE )
			bOpen = bClosing = false;
		return;
	}

	const long mouseX = userInput->getMouseX();
	const long mouseY = userInput->getMouseY();
	const bool click = userInput->isLeftClick();

	int button = -1;

	for ( int i = 0; i < COUNT; i++ )
	{
		if ( !layout.rows[i].contains( mouseX, mouseY ) )
			continue;

		// the keyboard keeps its line until the mouse is used again
		if ( click || userInput->getMouseXDelta() || userInput->getMouseYDelta() )
			selected = i;

		if ( click && layout.previous[i].contains( mouseX, mouseY ) )
			change( i, -1 );
		else if ( click && ( layout.next[i].contains( mouseX, mouseY ) || layout.values[i].contains( mouseX, mouseY ) ) )
			change( i, 1 );
	}

	for ( int i = 0; i < PanelLayout::BUTTON_COUNT; i++ )
	{
		if ( click && layout.buttons[i].contains( mouseX, mouseY ) )
			button = i;
	}

	if ( keyPressed( KEY_UP ) )
		selected = ( selected + COUNT - 1 ) % COUNT;
	if ( keyPressed( KEY_DOWN ) )
		selected = ( selected + 1 ) % COUNT;
	if ( keyPressed( KEY_LEFT ) )
		change( selected, -1 );
	if ( keyPressed( KEY_RIGHT ) )
		change( selected, 1 );
	if ( keyPressed( KEY_RETURN ) )
		button = PanelLayout::BUTTON_OK;
	if ( keyPressed( KEY_ESCAPE ) )
		button = PanelLayout::BUTTON_CANCEL;

	if ( button == -1 )
		return;

	soundSystem->playDigitalSample( LOG_VIDEOBUTTONS );

	if ( button == PanelLayout::BUTTON_DEFAULTS )
	{
		long old[COUNT];
		memcpy( old, values, sizeof( old ) );
		read( defaults );
		for ( int i = 0; i < COUNT; i++ )
		{
			if ( isLocked( i ) )
				values[i] = old[i];
		}
		return;
	}

	if ( button == PanelLayout::BUTTON_OK )
		write( prefs );

	bClosing = click;
	bOpen = bClosing;
}

// alignment: 0 left, 2 centered
void EngineOptionsPanel::drawText( const Rect& rect, const char* text, long textColor, int alignment )
{
	const long height = rect.bottom - rect.top;
	const long lineHeight = (long)font.height();
	const long y = rect.top + ( height > lineHeight ? ( height - lineHeight ) / 2 : 0 );

	// room for one more line, the text must not be cut or wrapped where the lines are close together
	font.render( text, rect.left, y, rect.right - rect.left, lineHeight * 2, textColor, false, alignment );
}

void EngineOptionsPanel::drawButton( const Rect& rect, const char* text, bool highlight )
{
	const long buttonColor = highlight ? HIGHLIGHT_COLOR : color;
	drawRect( guiRect( rect ), BACK_COLOR );
	drawEmptyRect( guiRect( rect ), buttonColor, buttonColor );
	drawText( rect, text, buttonColor, 2 );
}

void EngineOptionsPanel::renderButton()
{
	drawButton( openButton, OPEN_TEXT, openButton.contains( userInput->getMouseX(), userInput->getMouseY() ) );
}

void EngineOptionsPanel::render()
{
	const long mouseX = userInput->getMouseX();
	const long mouseY = userInput->getMouseY();

	const GUI_RECT screen = { 0, 0, Environment.screenWidth, Environment.screenHeight };
	drawRect( screen, 0xa0000000 );
	drawRect( guiRect( layout.panel ), BACK_COLOR );
	drawEmptyRect( guiRect( layout.panel ), color, color );
	drawText( layout.title, TITLE_TEXT, color, 2 );

	for ( int i = 0; i < COUNT; i++ )
	{
		const long rowColor = isLocked( i ) ? dimmed( color ) : i == selected ? HIGHLIGHT_COLOR : color;

		char text[128];
		snprintf( text, sizeof( text ), "%s%s", get( i ).label, get( i ).needsRestart ? " *" : "" );
		drawText( layout.rows[i], text, rowColor, 0 );
		drawText( layout.previous[i], "<", rowColor, 2 );
		drawText( layout.next[i], ">", rowColor, 2 );
		describe( i, values[i], text, sizeof( text ) );
		drawText( layout.values[i], text, rowColor, 2 );
	}

	drawText( layout.note, NOTE_TEXT, color, 0 );

	for ( int i = 0; i < PanelLayout::BUTTON_COUNT; i++ )
		drawButton( layout.buttons[i], BUTTON_TEXTS[i], layout.buttons[i].contains( mouseX, mouseY ) );
}
