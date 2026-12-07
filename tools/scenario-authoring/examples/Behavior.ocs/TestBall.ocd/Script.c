// Native Rock supplies the visual; this object supplies a bounce behavior.
local hit_count;
func Initialize()
{
    SetGraphics(nil,Rock);
    hit_count=0;
}
func Hit(int xdir,int ydir)
{
    ++hit_count;
    SetYDir(-12);
}
