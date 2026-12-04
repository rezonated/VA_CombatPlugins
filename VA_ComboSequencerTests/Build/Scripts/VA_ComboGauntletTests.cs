// Copyright (c) 2026 Vanan Andreas.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using Gauntlet;

// RunUnreal searches the UnrealGame namespace for test names, so the nodes live here and run as -test=VA_ComboSmoke and so on.
namespace UnrealGame
{
	/// <summary>
	/// Base of the VA_Combo nodes: a dedicated server and clients on the combo test game mode, each role running a controller from the
	/// VA_ComboSequencerTestRuntime module, or from VA_ComboSequencerAITestRuntime for VA_ComboAI. Under -build=editor the server role runs as
	/// EditorServer and the clients as EditorGame.
	///
	/// -VAComboNet=Legacy|Iris, default Iris, sets -UseIrisReplication on every role.
	/// -VAComboGAS=Off|On, default Off. On enables the GAS bridge and its test plugin and selects the GAS pawn with ?VAComboPawn=GAS. Off
	/// disables both, because the editor enables every plugin in the last build's receipt.
	/// -VAComboPackaged runs a packaged game instead, which PackageNetTests.ps1 makes, with -build=<staged directory> and the host project
	/// as -project. The launcher engine builds no dedicated server, so an extra client role hosts a listen server as a spectator and runs the
	/// server controller at 30 frames per second, the tick rate of a dedicated server. The package contains the GAS plugins exactly when
	/// -VAComboGAS=On, so no plugin arguments are passed.
	/// A node can enable more plugins and run another server controller.
	///
	/// Each role appends its results to <sync directory>/<role>.txt, which the report reads, because a Shipping build writes no log. In a
	/// Shipping build the roles also open the map URL and run -ExecCmds themselves, where the engine skips both. That build has no
	/// NetEmulation commands, so VA_ComboLatency and VA_ComboEvent run without lag or loss, and no VA.ComboSequencer.Debug variables, which
	/// the cheating attackers of VA_ComboCheat and VA_ComboCharge need, so those two nodes fail there with exit code 2, and RunComboTests.ps1
	/// leaves them out.
	/// </summary>
	public abstract class VA_ComboNode : UnrealTestNode<UnrealTestConfig>
	{
		const string Map = "/Engine/Maps/Entry?game=/Script/VA_ComboSequencerTestRuntime.VA_ComboTestGameMode";
		protected const string Connect = "open 127.0.0.1:7777";

		static readonly Regex ResultsArgument = new Regex("-VAComboResults=(?:\"([^\"]+)\"|(\\S+))", RegexOptions.IgnoreCase);

		// Seconds a role may spend starting, which takes longest for an editor binary, before the scenario timeout of its controller begins
		const float StartupSeconds = 300f;

		protected struct ClientRole
		{
			public string Controller;
			public string Args;
			public string ExecCmds;
		}

		protected abstract string Scenario { get; }

		// Seconds each controller runs before it fails with exit code 9
		protected abstract float TimeoutSeconds { get; }

		protected abstract ClientRole[] Clients { get; }

		// The controller of the server role
		protected virtual string ServerController { get { return "VA_ComboServer"; } }

		// Plugins the node enables on top of the test plugin and the GAS plugins of -VAComboGAS, each with a leading comma
		protected virtual string ExtraPlugins { get { return ""; } }

		protected static ClientRole Attacker(int Pawns, string ExecCmds = Connect, string Args = "")
		{
			return new ClientRole { Controller = "VA_ComboAttacker", Args = string.Format("-VAComboPawns={0} {1}", Pawns, Args).Trim(), ExecCmds = ExecCmds };
		}

		protected static ClientRole Observer(string ExecCmds = Connect)
		{
			return new ClientRole { Controller = "VA_ComboObserver", Args = "", ExecCmds = ExecCmds };
		}

		protected VA_ComboNode(UnrealTestContext InContext) : base(InContext)
		{
		}

		public override UnrealTestConfig GetConfiguration()
		{
			UnrealTestConfig Config = base.GetConfiguration();

			bool UseGAS = string.Equals(Globals.Params.ParseValue("VAComboGAS", "Off"), "On", StringComparison.OrdinalIgnoreCase);
			bool UseIris = !string.Equals(Globals.Params.ParseValue("VAComboNet", "Iris"), "Legacy", StringComparison.OrdinalIgnoreCase);
			bool Packaged = Globals.Params.ParseParam("VAComboPackaged");

			// The roles of one run signal each other with marker files here
			string SyncDir = Path.Combine(Path.GetTempPath(), "VA_ComboGauntlet", string.Format("{0}_{1:yyyyMMdd_HHmmss}_{2}", Scenario, DateTime.Now, Guid.NewGuid().ToString("N").Substring(0, 8)));
			Directory.CreateDirectory(SyncDir);

			string Plugins = Packaged ? ""
				: UseGAS ? " -EnablePlugins=VA_ComboSequencerTests,VA_ComboSequencerGAS,VA_ComboSequencerGASTests" + ExtraPlugins
				: " -EnablePlugins=VA_ComboSequencerTests" + ExtraPlugins + " -DisablePlugins=VA_ComboSequencerGAS,VA_ComboSequencerGASTests";
			string CommonArgs = string.Format("{0} -UseIrisReplication={1} -VAComboScenario={2} -VAComboTimeout={3} -VAComboSyncDir=\"{4}\"",
				Plugins, UseIris ? 1 : 0, Scenario, TimeoutSeconds, SyncDir);

			// A packaged run's first client role is the listen server
			ClientRole[] ClientRoles = Clients;
			int FirstClient = Packaged ? 1 : 0;
			List<UnrealTestRole> ClientTestRoles = Config.RequireRoles(UnrealTargetRole.Client, ClientRoles.Length + FirstClient);
			for (int Index = 0; Index < ClientRoles.Length; ++Index)
			{
				UnrealTestRole Role = ClientTestRoles[FirstClient + Index];
				Role.Controllers.Add(ClientRoles[Index].Controller);
				Role.CommandLine += CommonArgs + ResultsArgs(SyncDir, string.Format("Client{0}_{1}", Index + 1, ClientRoles[Index].Controller)) + " -nullrhi " + ClientRoles[Index].Args;

				// Uncapped clients would starve the server of CPU
				string ExecCmds = string.IsNullOrEmpty(ClientRoles[Index].ExecCmds) ? "t.MaxFPS 60" : "t.MaxFPS 60," + ClientRoles[Index].ExecCmds;
				Role.CommandLineParams.Add("ExecCmds", ExecCmds);
			}

			UnrealTestRole Server = Packaged ? ClientTestRoles[0] : Config.RequireRole(UnrealTargetRole.Server);
			Server.MapOverride = (UseGAS ? Map + "?VAComboPawn=GAS" : Map) + (Packaged ? "?listen?SpectatorOnly=1" : "");
			Server.Controllers.Add(ServerController);
			Server.CommandLine += CommonArgs + ResultsArgs(SyncDir, "Server_" + ServerController) + string.Format(" -VAComboClients={0}", ClientRoles.Length);
			if (Packaged)
			{
				Server.CommandLine += " -nullrhi";
				Server.CommandLineParams.Add("ExecCmds", "t.MaxFPS 30");
			}

			Config.MaxDuration = TimeoutSeconds + StartupSeconds;
			Config.AllRolesExit = true;
			Log.Info("{0}: net {1}, GAS {2}, {3}, sync directory {4}", Scenario, UseIris ? "Iris" : "Legacy", UseGAS ? "On" : "Off",
				Packaged ? "packaged game with a listen server" : "editor", SyncDir);
			return Config;
		}

		static string ResultsArgs(string SyncDir, string Role)
		{
			return string.Format(" -VAComboResults=\"{0}\"", Path.Combine(SyncDir, Role + ".txt"));
		}

		// The <key>=<value> lines a role wrote to its -VAComboResults file, in order, or none
		static List<KeyValuePair<string, string>> ReadResults(string CommandLine, out string ResultsPath)
		{
			Match Argument = ResultsArgument.Match(CommandLine ?? "");
			ResultsPath = Argument.Success ? (Argument.Groups[1].Success ? Argument.Groups[1].Value : Argument.Groups[2].Value) : "";
			List<KeyValuePair<string, string>> Values = new List<KeyValuePair<string, string>>();
			if (File.Exists(ResultsPath))
			{
				foreach (string Line in File.ReadAllLines(ResultsPath))
				{
					int Separator = Line.IndexOf('=');
					if (Separator > 0)
					{
						Values.Add(new KeyValuePair<string, string>(Line.Substring(0, Separator), Line.Substring(Separator + 1)));
					}
				}
			}
			return Values;
		}

		/// <summary>
		/// A Shipping build writes no log, so a role without the Gauntlet exit line takes its exit code and reason from its results file. A role
		/// that passed but whose process then ended with another code, for example a crash during shutdown, fails.
		/// </summary>
		protected override UnrealProcessResult GetExitCodeAndReason(StopReason InReason, UnrealLog InLog, UnrealRoleArtifacts InArtifacts, out string ExitReason, out int ExitCode)
		{
			List<KeyValuePair<string, string>> Values = ReadResults(InArtifacts.SessionRole.CommandLine, out string ResultsPath);
			string Exit = Values.LastOrDefault(Value => Value.Key == "exit").Value;
			if (!InLog.HasTestExitCode && !InArtifacts.AppInstance.WasKilled && int.TryParse(Exit, out ExitCode))
			{
				string Reason = Values.LastOrDefault(Value => Value.Key == "reason").Value;
				if (ExitCode == 0 && InArtifacts.AppInstance.ExitCode != 0)
				{
					ExitCode = InArtifacts.AppInstance.ExitCode;
					ExitReason = string.Format("The role passed ({0}), then its process exited with code {1}", Reason, ExitCode);
					return UnrealProcessResult.Unknown;
				}
				ExitReason = string.Format("Tests exited with error code {0}: {1} ({2})", ExitCode, Reason, ResultsPath);
				return ExitCode == 0 ? UnrealProcessResult.ExitOk : UnrealProcessResult.TestFailure;
			}
			return base.GetExitCodeAndReason(InReason, InLog, InArtifacts, out ExitReason, out ExitCode);
		}

		/// <summary>
		/// Logs one VA_COMBO_ROLE line per role with the node, the role, its exit code, its log path and its results, for the runner's summary.
		/// The results come from the role's results file, or from its VA_COMBO_RESULT log lines when the file is missing.
		/// </summary>
		public override ITestReport CreateReport(TestResult Result)
		{
			ITestReport Report = base.CreateReport(Result);

			foreach (UnrealRoleResult RoleResult in RoleResults)
			{
				string LogPath = RoleResult.Artifacts?.LogPath ?? "";
				List<KeyValuePair<string, string>> Values = ReadResults(RoleResult.Artifacts?.SessionRole?.CommandLine, out string ResultsPath);
				IEnumerable<string> Lines = Values.Select(Value => Value.Key + "=" + Value.Value);
				if (Values.Count == 0 && File.Exists(LogPath))
				{
					Lines = Regex.Matches(File.ReadAllText(LogPath), @"VA_COMBO_RESULT (\S+=[^\r\n]*)").Cast<Match>().Select(M => M.Groups[1].Value.Trim());
				}
				string Role = string.IsNullOrEmpty(ResultsPath) ? RoleResult.Artifacts?.SessionRole?.RoleType.ToString() : Path.GetFileNameWithoutExtension(ResultsPath);
				Log.Info("VA_COMBO_ROLE {0} {1} exit={2} log={3} | {4}", GetType().Name, Role, RoleResult.ExitCode, LogPath, string.Join(" | ", Lines));
			}

			return Report;
		}
	}

	/// <summary>
	/// An attacker plays 5 CG_VA_Basic runs with presses in the windows of A and B while an observer watches its pawn.
	/// Attacker: 5 runs, 15 steps started, 0 rejections. Server: 15 accepted, 0 rejected. Observer: at least 15 montage starts.
	/// </summary>
	public class VA_ComboSmoke : VA_ComboNode
	{
		public VA_ComboSmoke(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Smoke"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(2), Observer() }; } }
	}

	/// <summary>
	/// An attacker with VA.ComboSequencer.Debug.SendStepsEarly 1 presses every 50 ms for 10 s.
	/// Server: at least 1 rejected and no step accepted earlier than allowed. Attacker: at least 1 OnStepRejected and no running graph at the end.
	/// </summary>
	public class VA_ComboCheat : VA_ComboNode
	{
		public VA_ComboCheat(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Cheat"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(1) }; } }
	}

	/// <summary>
	/// An attacker loops CG_VA_Basic. The observer connects 2 s after the attacker's first step.
	/// Observer: the first montage start on the attacker's pawn is past position 0, or a later start follows.
	/// </summary>
	public class VA_ComboLateJoin : VA_ComboNode
	{
		public VA_ComboLateJoin(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "LateJoin"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(1), Observer("") }; } }
	}

	/// <summary>
	/// Two attackers with NetEmulation.PktLag 150 and NetEmulation.PktLoss 5 play 3 runs each.
	/// Each attacker: 3 runs complete and no graph runs 10 s after the last press.
	/// </summary>
	public class VA_ComboLatency : VA_ComboNode
	{
		const string Emulation = "NetEmulation.PktLag 150,NetEmulation.PktLoss 5," + Connect;

		public VA_ComboLatency(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Latency"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(2, Emulation), Attacker(2, Emulation) }; } }
	}

	/// <summary>
	/// Four attackers attack the nearest pawn for 120 s.
	/// No ensure and no error line from the plugin log categories on any role, and every role exits 0.
	/// </summary>
	public class VA_ComboSoak : VA_ComboNode
	{
		public VA_ComboSoak(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Soak"; } }
		protected override float TimeoutSeconds { get { return 420f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(4), Attacker(4), Attacker(4), Attacker(4) }; } }
	}

	/// <summary>
	/// Charge levels on CG_VA_Charge. An honest attacker with NetEmulation.PktLag 150 and NetEmulation.PktLoss 5 plays 6 runs that hold 0, 0.7
	/// and 1.2 s in turn. A cheating attacker with VA.ComboSequencer.Debug.ClaimLongHolds 1 taps 4 runs.
	/// Honest: 6 complete runs on B, C and D in turn, no rejection. Cheat: at least 1 OnStepRejected. Server: at least 1 rejected, none early.
	/// </summary>
	public class VA_ComboCharge : VA_ComboNode
	{
		const string Emulation = "NetEmulation.PktLag 150,NetEmulation.PktLoss 5," + Connect;

		public VA_ComboCharge(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Charge"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(2, Emulation), Attacker(2, Connect, "-VAComboChargeCheat") }; } }
	}

	/// <summary>
	/// Game code raises Confirm, which takes A of CG_VA_Confirm to B. An honest attacker with NetEmulation.PktLag 150 and NetEmulation.PktLoss 5
	/// reports it to the server through a test RPC before it raises it locally, in 5 runs. A cheating attacker raises it only locally, in 4 runs.
	/// Honest: 5 complete runs, no rejection. Cheat: at least 1 OnStepRejected. Server: at least 1 step cancelled for an event not seen on the
	/// server, none accepted early, and the server-only test payload on B ran 5 times: once per honest run, never for the cheater.
	/// </summary>
	public class VA_ComboEvent : VA_ComboNode
	{
		const string Emulation = "NetEmulation.PktLag 150,NetEmulation.PktLoss 5," + Connect;

		public VA_ComboEvent(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "Event"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override ClientRole[] Clients { get { return new[] { Attacker(2, Emulation), Attacker(2, Connect, "-VAComboEventCheat") }; } }
	}

	/// <summary>
	/// The server spawns two pawns of the game mode's pawn class in front of the observer's pawn, each possessed by an AAIController. One runs a
	/// behavior tree, the other a StateTree through UStateTreeAIComponent, and both play CG_VA_Auto at the observer's pawn in a loop.
	/// Server: each AI pawn finished 3 runs that started A and B, every step aimed at the observer's pawn, no plugin error or ensure.
	/// Observer: at least 6 montage starts on each AI pawn that alternate A and B, and no second start of the montage that started last.
	/// The observer turns off AbilitySystem.AllowSimulatedMontageRestart. With it on, GAS starts a montage again on a simulated proxy when an
	/// update saying the montage still plays arrives after the local copy began its own blend-out. The test montages begin it at 0.767 s,
	/// on a frame of both the 30 Hz server and the 60 fps client, so GAS restarted 1 to 6 natural ends per AI pawn in each GAS run.
	/// </summary>
	public class VA_ComboAI : VA_ComboNode
	{
		public VA_ComboAI(UnrealTestContext InContext) : base(InContext)
		{
		}

		protected override string Scenario { get { return "AI"; } }
		protected override float TimeoutSeconds { get { return 240f; } }
		protected override string ServerController { get { return "VA_ComboAIServer"; } }
		protected override string ExtraPlugins { get { return ",VA_ComboSequencerAITests"; } }
		protected override ClientRole[] Clients
		{
			get { return new[] { new ClientRole { Controller = "VA_ComboAIObserver", Args = "", ExecCmds = Connect } }; }
		}
	}
}
