/**
	Script GUI Scrolling Test
	A scrolled list in which many rows reach out of their window: long text, decorations, meshes, children outside of
	their parent. Parts of a row must stay visible as long as they reach into the list, even if the row itself is
	scrolled out of view.

	The menu does not change on its own and is the same in every run, so screenshots can be compared.
	Call OpenScrollTest from the console to look at other rows or positions.
*/

static g_scroll_test_menu;

func Initialize()
{
	DrawMaterialQuad("Earth", 0, 250, LandscapeWidth(), 250, LandscapeWidth(), LandscapeHeight(), 0, LandscapeHeight());
}

func InitializePlayer(int plr)
{
	GetCrew(plr)->SetPosition(100, 235);
	OpenScrollTest(0);
}

// Opens the list. seed selects the order of the rows. offset (in 1/10 em) moves the content up without a scroll bar.
// kind limits the list to one kind of rows (see MakeScrollTestRow).
global func OpenScrollTest(int seed, int offset, int amount, kind)
{
	if (g_scroll_test_menu) GuiClose(g_scroll_test_menu);
	var list = { Style = GUI_VerticalLayout };
	if (offset)
	{
		list.Style |= GUI_FitChildren;
		list.Top = ToEmString(-offset);
		list.Bottom = ToEmString(-offset);
	}
	amount = amount ?? 60;
	for (var i = 0; i < amount; ++i)
	{
		// All kinds of rows take turns, seed changes their neighbours
		var row_kind = kind ?? (i * (1 + 2 * (seed % 5)) + seed + i / 20) % 20;
		list[Format("row%04d", i)] = MakeScrollTestRow(i, row_kind);
	}
	g_scroll_test_menu = GuiOpen(
	{
		Style = GUI_Multiple,
		Left = "20%", Right = "70%", Top = "25%", Bottom = "75%",
		BackgroundColor = RGB(20, 20, 20),
		list = list
	});
	return g_scroll_test_menu;
}

global func MakeScrollTestRow(int i, int kind)
{
	var long_text = Format("Row %d has a text which is much longer than the window and has to be broken into several lines of text, because it does not fit into a single one. This is the end of row %d.", i, i);
	var row = { Priority = i + 1, Bottom = "1em", BackgroundColor = RGBa(40 * (i % 5), 80 * (i % 3), 100, 100) };
	if (kind == 0) row.Text = Format("Row %d", i);
	// Text that is higher than its window, for all alignments
	if (kind == 1) row.Text = long_text;
	if (kind == 2) { row.Text = long_text; row.Style = GUI_TextVCenter; }
	if (kind == 3) { row.Text = long_text; row.Style = GUI_TextBottom | GUI_TextRight; }
	if (kind == 4) { row.Text = long_text; row.Style = GUI_FitChildren | GUI_TextHCenter; }
	if (kind == 5) { row.Text = Format("Row %d|<i>second</i> line|<c ff0000>third</c> {{Rock}} line", i); row.Style = GUI_NoCrop; }
	// Decorations and pictures
	if (kind == 6) { row.Decoration = GUI_MenuDeco; row.Text = Format("Row %d", i); }
	if (kind == 7) { row.Symbol = Icon_Number; row.Bottom = "2em"; }
	if (kind == 8) { row.Symbol = Clonk; row.Bottom = "2em"; row.Text = long_text; }
	if (kind == 9) { row.Symbol = Lorry; }
	if (kind == 10) row.Symbol = GetScrollTestObject(false);
	if (kind == 11) row.Symbol = GetScrollTestObject(true);
	// Children outside of their parent
	if (kind == 12 || kind == 13)
	{
		if (kind == 12) row.Style = GUI_NoCrop;
		row.above = { Left = "10%", Right = "30%", Top = "-5em", Bottom = "-3em", BackgroundColor = RGBa(255, 0, 0, 100), Text = "above", inner = { Left = "50%", Top = "-2em", Bottom = "0em", Symbol = Rock } };
		row.below = { Left = "40%", Right = "60%", Top = "4em", Bottom = "6em", BackgroundColor = RGBa(0, 255, 0, 100), Text = "below", inner = { Left = "50%", Top = "4em", Bottom = "6em", Symbol = Icon_Number } };
	}
	if (kind == 14)
	{
		row.Bottom = "3em";
		row.icon = { Right = "2em", Bottom = "2em", Symbol = Hammer };
		row.text = { Left = "2em", Text = long_text, Style = GUI_TextVCenter };
	}
	// Own scroll bars and layouts
	if (kind == 15) { row.Bottom = "3em"; row.Text = long_text; row.Right = "50%"; }
	if (kind == 16)
	{
		row.Bottom = "4em";
		row.Style = GUI_VerticalLayout;
		for (var j = 0; j < 8; ++j)
			row[Format("line%d", j)] = { Bottom = "1em", Text = Format("Line %d of row %d", j, i) };
	}
	if (kind == 17 || kind == 18)
	{
		row.Bottom = "0em";
		row.Style = GUI_FitChildren;
		if (kind == 17) row.Style |= GUI_GridLayout; else row.Style |= GUI_TightGridLayout;
		var symbols = [Rock, Icon_Number, Clonk, Loam, Wood];
		for (var j = 0; j < 25; ++j)
			row[Format("cell%02d", j)] = { Right = "2em", Bottom = ["2em", "3em"][j % 2], Symbol = symbols[j % 5], count = { Text = Format("%dx", j), Style = GUI_TextRight | GUI_TextBottom } };
	}
	if (kind == 19) { row.Scale = 150; row.Text = long_text; row.Margin = ["1em", "0.5em"]; }
	return row;
}

// Objects used as pictures: with an overlay outside of the picture, or a mesh that is bigger than the picture
global func GetScrollTestObject(bool mesh)
{
	var obj;
	if (mesh)
	{
		if (obj = FindObject(Find_ID(Barrel))) return obj;
		obj = CreateObject(Barrel, 20, 20);
		obj.PictureTransformation = Trans_Scale(3000);
	}
	else
	{
		if (obj = FindObject(Find_ID(Icon_Number))) return obj;
		obj = CreateObject(Icon_Number, 20, 20);
		obj->SetGraphics(nil, Icon_Number, 1, GFXOV_MODE_Picture);
		obj->SetObjDrawTransform(2000, 0, 0, 0, 2000, 30000, 1);
	}
	obj.Visibility = VIS_None;
	obj->SetAction(nil);
	obj->SetCategory(C4D_StaticBack);
	return obj;
}
