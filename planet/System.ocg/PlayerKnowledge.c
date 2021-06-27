/**
	Player knowledge and starting inventory.
	Adapted from Marky's PlayerKnowledge library in DynBoxClonk.
*/

static const PlayerKnowledge = new _Player
{
	// Override this method to customize placement without replacing profile handling.
	PlaceStartingEquipment = func (proplist start, int x, int y, id default_crew)
	{
		start = start ?? {};
		var base;
		for (var pair in start.Buildings ?? [])
			for (var i = 0; i < pair[1]; ++i)
			{
				var site = [x, y];
				if (!start.EnforcePosition) site = this->FindStartPosition(pair[0], x, y, true);
				if (!site) continue;
				var building = CreateConstruction(pair[0], site[0], site[1], this, 100, true);
				if (!building || base) continue;
				var entrance = building->GetEntranceRectangle();
				if (entrance[2] && entrance[3])
				{
					base = building;
					x = base->GetX();
					y = base->GetY();
				}
			}
		var crew = start.Crew ?? [];
		if (start.Crew == nil && default_crew) crew = [[default_crew, 1]];
		for (var kind in ["Material", "Vehicles", "Crew"])
		{
			var items = start[kind] ?? [];
			if (kind == "Crew") items = crew;
			var spread = 30;
			if (kind == "Material") spread = 10;
			for (var entry in items)
				for (var j = 0; j < entry[1]; ++j)
				{
					if (base && kind == "Material")
					{
						base->CreateContents(entry[0]);
						continue;
					}
					var pos = [x - spread + Random(2 * spread), y];
					if (!start.EnforcePosition)
						pos = this->FindStartPosition(entry[0], pos[0], y, false, kind == "Vehicles", kind == "Crew");
					if (!pos) continue;
					if (kind == "Crew")
						this->PlaceCrewMember(entry[0], pos[0], pos[1], base);
					else
					{
						var item = CreateObject(entry[0], pos[0], pos[1], this);
						if (item && base) { item->Enter(base); item->SetCommand("Exit"); }
					}
				}
		}
		return [x, y];
	},

	InitializeLoadout = func (proplist start)
	{
		this.Data.Knowledge = [];
		this.Data.BaseMaterial = [];
		this.Data.BaseProduction = [];
		if (!start) return;
		if (start.Knowledge) this->GiveKnowledge(start.Knowledge);
		// Never share a mutable array with another player or a script constant.
		if (start.BaseMaterial)
			for (var item in start.BaseMaterial)
				PushBack(this.Data.BaseMaterial, [item[0], item[1]]);
		if (start.BaseProduction)
			for (var item in start.BaseProduction)
				PushBack(this.Data.BaseProduction, [item[0], item[1]]);
	},

	GetKnowledge = func (int index, int category)
	{
		for (var plan in this.Data.Knowledge ?? [])
		{
			if (category && !(plan->GetCategory() & category)) continue;
			if (!index--) return plan;
		}
		return nil;
	},

	HasKnowledge = func (id plan)
	{
		return IsValueInArray(this.Data.Knowledge ?? [], plan);
	},

	GiveKnowledge = func (plan)
	{
		if (GetType(plan) == C4V_Array)
		{
			var success = true;
			for (var entry in plan)
				if (!this->GiveKnowledge(entry)) success = false;
			return success;
		}
		if (GetType(plan) != C4V_Def) return false;
		if (!this.Data.Knowledge) this.Data.Knowledge = [];
		if (!this->HasKnowledge(plan)) PushBack(this.Data.Knowledge, plan);
		return true;
	},

	RemoveKnowledge = func (plan)
	{
		if (GetType(plan) == C4V_Array)
		{
			var success = true;
			for (var entry in plan)
				if (!this->RemoveKnowledge(entry)) success = false;
			return success;
		}
		return RemoveArrayValue(this.Data.Knowledge ?? [], plan);
	}
};

// Compatibility for scripts that grant a plan to every player using nil.
global func SetPlrKnowledge(int player_id, id plan, bool remove)
{
	if (player_id == nil)
	{
		var changed = false;
		for (var player in GetPlayers())
			if (SetPlrKnowledge(player.ID, plan, remove)) changed = true;
		return changed;
	}
	var target = GetPlayer(player_id);
	if (!target) return false;
	if (remove) return target->RemoveKnowledge(plan);
	return target->GiveKnowledge(plan);
}

global func GetPlrKnowledge(int player_id, id plan, int index, int category)
{
	var player = GetPlayer(player_id);
	if (!player) return false;
	if (plan) return player->HasKnowledge(plan);
	return player->GetKnowledge(index, category);
}
