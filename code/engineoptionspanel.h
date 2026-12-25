#ifndef ENGINEOPTIONSPANEL_H
#define ENGINEOPTIONSPANEL_H

#ifndef AFONT_H
#include"afont.h"
#endif

#include"engine_options.h"
#include<vector>

class CPrefs;

// The panel for the options this port adds, opened from the graphics page of the options screen. It writes to
// prefs, which the options screen saves and applies on OK, and reads again on Cancel.
class EngineOptionsPanel
{
public:

	EngineOptionsPanel();

	// used: what the button to open the panel must not cover
	void init( const aFont& newFont, long newColor, const engine_options::Rect& area, const std::vector<engine_options::Rect>& used );

	void begin( const CPrefs& prefs, bool inMission );
	bool isOpen() const { return bOpen; }

	bool updateButton();	// true: open the panel
	void renderButton();

	void update( CPrefs& prefs, const CPrefs& defaults );
	void render();

private:

	void read( const CPrefs& prefs );
	void write( CPrefs& prefs ) const;
	void change( int id, int direction );
	bool isLocked( int id ) const;
	void drawText( const engine_options::Rect& rect, const char* text, long textColor, int alignment );
	void drawButton( const engine_options::Rect& rect, const char* text, bool highlight );

	aFont							font;
	long							color;
	bool							bOpen;
	bool							bClosing;
	bool							bInMission;
	int								selected;
	long							values[engine_options::COUNT];
	engine_options::Rect			openButton;
	engine_options::PanelLayout		layout;
};

#endif // ENGINEOPTIONSPANEL_H
